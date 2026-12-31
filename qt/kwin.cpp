// SPDX-License-Identifier: MIT
#include "kwin.h"

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#include <QtCore/QDir>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSocketNotifier>
#include <QtCore/QStandardPaths>
#include <QtDBus/QDBusArgument>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusConnectionInterface>
#include <QtDBus/QDBusMetaType>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusServiceWatcher>
#include <QtDBus/QDBusUnixFileDescriptor>

static void Resources() { Q_INIT_RESOURCE(kwin); }

namespace kwin {
namespace {
const QString kKWin = "org.kde.KWin", kScripting = "org.kde.kwin.Scripting", kShots = "org.kde.KWin.ScreenShot2";
const QString kAccel = "org.kde.kglobalaccel", kAccelFace = "org.kde.KGlobalAccel";
const QString kScript = "freelight";  // its name inside KWin
const QString kPath = "/KWin", kFace = "org.freelight.KWin";  // where the script finds us
const QString kEscOwner = "freelight", kEscAction = "end-effect";
constexpr int kStuck = 3000;  // ms: no key is held that long; its release was lost
constexpr int kHold = 15000;  // ms: so long the script waits for an answer. After 25 s D-Bus would give up, and the script with it

QDBusConnection Bus() { return QDBusConnection::sessionBus(); }

QDBusMessage Message(const QString& service, const QString& path, const QString& face, const QString& method, const QVariantList& args) {
  QDBusMessage m = QDBusMessage::createMethodCall(service, path, face, method);
  m.setArguments(args);
  m.setAutoStartService(false);
  return m;
}
}  // namespace

void CleanUp() {
  QDBusConnectionInterface* names = Bus().interface();
  if (!names || !names->isServiceRegistered(kKWin)) return;
  Bus().call(Message(kKWin, "/Scripting", kScripting, "unloadScript", {kScript}), QDBus::Block, 500);
  if (names->isServiceRegistered(kAccel))
    Bus().call(Message(kAccel, "/kglobalaccel", kAccelFace, "unregister", {kEscOwner, kEscAction}), QDBus::Block, 500);
}

bool Read(const QByteArray& json, std::vector<Window>* windows, std::map<std::string, QRectF>* areas) {
  const QJsonDocument d = QJsonDocument::fromJson(json);
  if (!d.isObject() || !d["windows"].isArray()) return false;
  const auto rect = [](const QJsonValue& v) { return QRectF(v[0].toDouble(), v[1].toDouble(), v[2].toDouble(), v[3].toDouble()); };
  windows->clear();
  for (const QJsonValue v : d["windows"].toArray()) {
    Window w;
    const QRectF at = rect(v["at"]);
    w.app = v["app"].toString().toStdString();
    w.title = v["title"].toString().toStdString();
    w.x = at.x(), w.y = at.y(), w.w = at.width(), w.h = at.height();
    w.pid = v["pid"].toInt();
    w.focused = v["focused"].toBool();
    w.fullscreen = v["full"].toBool();
    w.own = w.pid == int(getpid());
    w.id = v["id"].toString().toStdString();
    windows->push_back(std::move(w));
  }
  areas->clear();
  const QJsonObject a = d["areas"].toObject();
  for (auto i = a.begin(); i != a.end(); ++i) (*areas)[i.key().toStdString()] = rect(i.value());
  return true;
}

// -------------------------------------------------------------------------- KWin comes and goes
Link::Link(Host& host) : host_(host) {
  Resources();
  qDBusRegisterMetaType<QList<int>>();
  // The script calls Next and waits; if there is nothing to say for a while, it is told that.
  patience_.setSingleShot(true);
  patience_.setInterval(kHold);
  connect(&patience_, &QTimer::timeout, this, [this] {
    if (std::exchange(asks_, false)) Bus().send(asking_.createReply(QString()));
  });
  // It should ask again at once. If it does not, its question was lost: a new one.
  deaf_.setSingleShot(true);
  deaf_.setInterval(1000);
  connect(&deaf_, &QTimer::timeout, this, [this] {
    if (!Here() || asks_ || loading_ || !HasNews()) return;
    Log("kwin: the script does not listen any more, loading it again");
    LoadScript(3);
  });
  escStuck_.setSingleShot(true);
  escStuck_.setInterval(kStuck);
  connect(&escStuck_, &QTimer::timeout, this, &Link::EscUp);
  if (!Bus().isConnected()) return;
  Bus().registerVirtualObject(kPath, this);
  watcher_ = new QDBusServiceWatcher(this);
  watcher_->setConnection(Bus());
  watcher_->setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
  watcher_->addWatchedService(kKWin);
  watcher_->addWatchedService(kAccel);
  watcher_->addWatchedService(kShots);
  connect(watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this, &Link::OwnerChanged);
  // Once and for all: Esc is told at the place of our component, which is there as soon as it is registered.
  const QString place = "/component/" + kEscOwner, face = "org.kde.kglobalaccel.Component";
  Bus().connect(kAccel, place, face, "globalShortcutPressed", this, SLOT(Pressed(QString, QString, qlonglong)));
  Bus().connect(kAccel, place, face, "globalShortcutReleased", this, SLOT(Released(QString, QString, qlonglong)));
  accel_ = Bus().interface()->isServiceRegistered(kAccel);
  const QString owner = Bus().interface()->serviceOwner(kKWin);
  if (!owner.isEmpty()) OwnerChanged(kKWin, QString(), owner);
}

Link::~Link() { Stop(); }

void Link::Stop() {
  if (std::exchange(stopped_, true)) return;
  ++life_;
  delete std::exchange(watcher_, nullptr);
  patience_.stop();
  deaf_.stop();
  escStuck_.stop();
  if (asks_) Bus().send(asking_.createReply(QString(escDown_ ? "up" : "")));
  asks_ = false;
  if (Here()) CleanUp();
  Bus().unregisterObject(kPath);
}

void Link::Settle(int ms) {
  if (!Here()) return;
  QEventLoop loop;
  QTimer look, end;
  connect(&look, &QTimer::timeout, &loop, [&] {
    if (!Here() || (sees_ && pictures_ != Unknown)) loop.quit();
  });
  connect(&end, &QTimer::timeout, &loop, &QEventLoop::quit);
  look.start(5);
  end.start(ms);
  loop.exec(QEventLoop::ExcludeUserInputEvents);
}

void Link::OwnerChanged(const QString& name, const QString&, const QString& now) {
  if (stopped_) return;
  if (name == kAccel) {
    accel_ = !now.isEmpty();
    escFails_ = false;
    return Changed();
  }
  if (name == kShots) {  // KWin is on the bus a moment before this part of it
    if (!Here()) return;
    if (!now.isEmpty()) return AskAboutPictures();
    pictures_ = No;
    return Changed();
  }
  if (Here()) Gone();
  owner_ = now;
  if (Here()) Came();
  Changed();
}

void Link::Came() {
  Log("kwin: it is there");
  LoadScript(3);
  AskAboutPictures();
}

void Link::Gone() {
  Log("kwin: it is gone");
  ++life_;
  owner_.clear();
  sees_ = loading_ = asks_ = saidFollow_ = saidEsc_ = escOurs_ = escFails_ = false;
  words_.clear();
  EscUp();
  windows_.clear();
  areas_.clear();
  version_ = 0;
  pictures_ = Unknown;
}

void Link::Changed() {
  if (!stopped_) host_.KWinChanged();
}

void Link::Call(const QString& service, const QString& path, const QString& face, const QString& method, const QVariantList& args, Answer answer) {
  auto* w = new QDBusPendingCallWatcher(Bus().asyncCall(Message(service, path, face, method, args), 5000), this);
  connect(w, &QDBusPendingCallWatcher::finished, this, [this, answer, life = life_](QDBusPendingCallWatcher* w) {
    w->deleteLater();
    if (life == life_ && answer) answer(w->reply());
  });
}

// -------------------------------------------------------------------------- the script
// One may still be there, of a Freelight that has crashed. KWin takes it away a moment after it was told to.
void Link::LoadScript(int left) {
  loading_ = true;
  asks_ = saidFollow_ = saidEsc_ = false;
  words_.clear();
  if (!script_) {
    QFile text(":/kwin_script.js");
    if (!text.open(QIODevice::ReadOnly)) return Log("kwin: the script is missing");
    QByteArray js = text.readAll();
    js.replace("@APP@", Bus().baseService().toUtf8());
    js.replace("@PID@", QByteArray::number(int(getpid())));
    const QString place = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    script_ = std::make_unique<QTemporaryFile>((place.isEmpty() ? QDir::tempPath() : place) + "/freelight-XXXXXX.js");
    if (!script_->open() || script_->write(js) != js.size() || !script_->flush()) {
      Log("kwin: cannot write the script (%s)", qPrintable(script_->errorString()));
      return script_.reset();
    }
  }
  Call(kKWin, "/Scripting", kScripting, "unloadScript", {kScript}, [this, left](const QDBusMessage&) {
    Call(kKWin, "/Scripting", kScripting, "loadScript", {script_->fileName(), kScript}, [this, left](const QDBusMessage& m) {
      const int id = m.type() == QDBusMessage::ReplyMessage ? m.arguments().value(0, -1).toInt() : -1;
      if (id >= 0) return RunScript(id, 0);
      if (left > 0) {
        QTimer::singleShot(100, this, [this, left, life = life_] {
          if (life == life_) LoadScript(left - 1);
        });
        return;
      }
      loading_ = false;
      Log("kwin: it does not take the script (%s)", qPrintable(m.errorMessage()));
    });
  });
}

void Link::RunScript(int id, int way) {
  const QString number = QString::number(id);
  const auto next = [this, id, way] {  // it asks as soon as it runs
    loading_ = asks_ ? false : way < 2;
    if (asks_) return;
    if (way < 2) return RunScript(id, way + 1);
    Log("kwin: the script does not run");
  };
  const auto look = [this, next](const QDBusMessage& m) {
    if (m.type() == QDBusMessage::ErrorMessage) return next();
    QTimer::singleShot(500, this, [this, next, life = life_] {
      if (life == life_) next();
    });
  };
  // Plasma 6 has it at the first place, Plasma 5 at the second. Both number the scripts by how many there are, so after
  // one was taken away two may have the same number, and the later one is at no place at all. start runs all that do not run yet.
  if (way == 0) Call(kKWin, "/Scripting/Script" + number, "org.kde.kwin.Script", "run", {}, look);
  else if (way == 1) Call(kKWin, "/" + number, "org.kde.kwin.Script", "run", {}, look);
  else Call(kKWin, "/Scripting", kScripting, "start", {}, look);
}

bool Link::handleMessage(const QDBusMessage& m, const QDBusConnection&) {
  // Any program of the user could call this and tell stories.
  if (stopped_ || m.interface() != kFace || owner_.isEmpty() || m.service() != owner_) return false;
  const QVariantList a = m.arguments();
  if (m.member() == "Next") {
    if (asks_) Bus().send(asking_.createReply(QString()));
    asking_ = m;
    asking_.setDelayedReply(true);
    asks_ = true;
    patience_.start();
    Say();
  } else if (m.member() == "Pointer" && a.size() == 2) {
    host_.PointerAt(a[0].toDouble(), a[1].toDouble());
  } else if (m.member() == "Windows" && a.size() == 1) {
    if (!Read(a[0].toString().toUtf8(), &windows_, &areas_)) return false;
    if (!std::exchange(sees_, true)) {
      Log("kwin: the script tells %zu windows", windows_.size());
      Changed();
    }
    host_.WindowsChanged();
  } else {
    return false;
  }
  if (m.member() != "Next") Bus().send(m.createReply());
  return true;
}

void Link::Say() {
  if (!Here() || !HasNews()) return;
  if (!asks_) {
    if (!deaf_.isActive()) deaf_.start();
    return;
  }
  asks_ = false;
  if (std::exchange(saidFollow_, follow_) != follow_) words_ << (follow_ ? "follow" : "rest");
  if (std::exchange(saidEsc_, escOurs_) != escOurs_) words_ << (escOurs_ ? "esc" : "noesc");
  patience_.stop();
  Bus().send(asking_.createReply(std::exchange(words_, QStringList()).join(' ')));
}

void Link::Follow(bool on) {
  follow_ = on;
  Say();
}

QRectF Link::Area(const std::string& screen, double x, double y) const {
  auto i = areas_.find(screen);
  if (i == areas_.end()) i = areas_.find(std::to_string(int(x)) + "," + std::to_string(int(y)));
  return i == areas_.end() ? QRectF() : i->second;
}

// -------------------------------------------------------------------------- Esc
void Link::TakeEsc(bool take, std::function<void()> done) {
  if (!Here() || !accel_) return done();
  if (!take) {
    if (!escDown_) return FreeEsc(std::move(done));
    freeEsc_ = true;
    return freed_.push_back(std::move(done));
  }
  if (std::exchange(freeEsc_, false)) {  // still ours
    for (const auto& f : std::exchange(freed_, {})) f();
    return done();
  }
  const QStringList id = {kEscOwner, kEscAction, "Freelight", QString::fromWCharArray(Tr(L"End the effect", L"Effekt beenden"))};
  escOurs_ = true;
  Say();
  Call(kAccel, "/kglobalaccel", kAccelFace, "doRegister", {id}, nullptr);
  const uint now = 2, notAsStored = 4;  // SetPresent, NoAutoloading
  Call(kAccel, "/kglobalaccel", kAccelFace, "setShortcut",
       {id, QVariant::fromValue(QList<int>{int(Qt::Key_Escape)}), now | notAsStored}, [this, done](const QDBusMessage& m) {
         QList<int> got;
         if (!m.arguments().isEmpty()) got = qdbus_cast<QList<int>>(m.arguments()[0]);
         if (!got.contains(int(Qt::Key_Escape))) {  // another program has it already
           Log("kwin: Esc cannot be had (%s)", qPrintable(m.errorMessage()));
           escFails_ = true;
           Changed();
         }
         done();
       });
}

void Link::FreeEsc(std::function<void()> done) {
  escOurs_ = false;
  Say();
  Call(kAccel, "/kglobalaccel", kAccelFace, "unregister", {kEscOwner, kEscAction}, [done](const QDBusMessage&) { done(); });
}

void Link::Pressed(const QString& component, const QString& action, qlonglong) {
  if (stopped_ || component != kEscOwner || action != kEscAction) return;
  escStuck_.start();
  if (std::exchange(escDown_, true)) return;  // it repeats
  words_ << "down";
  Say();
  host_.EscPressed();
}

void Link::Released(const QString& component, const QString& action, qlonglong) {
  if (!stopped_ && component == kEscOwner && action == kEscAction) EscUp();
}

void Link::EscUp() {
  escStuck_.stop();
  if (!std::exchange(escDown_, false)) return;
  if (Here()) words_ << "up", Say();
  const auto freed = std::exchange(freed_, {});
  const auto done = [freed] {
    for (const auto& f : freed) f();
  };
  if (!std::exchange(freeEsc_, false)) return;
  if (Here() && accel_) FreeEsc(done);
  else done();
}

// -------------------------------------------------------------------------- pictures
// Whether we may is only known from an answer: up to Plasma 6.7 KWin looks for our .desktop file, later versions let everybody.
void Link::AskAboutPictures() {
  pictures_ = Unknown;
  Call(kShots, "/org/kde/KWin/ScreenShot2", "org.freedesktop.DBus.Properties", "Get", {kShots, "Version"}, [this](const QDBusMessage& m) {
    if (m.type() == QDBusMessage::ErrorMessage) {
      Log("kwin: no pictures of the screen yet (%s)", qPrintable(m.errorName()));
      if (pictures_ == Unknown) pictures_ = No;
      return Changed();
    }
    version_ = m.arguments().value(0).value<QDBusVariant>().variant().toInt();
    TakePicture("", "", [this](QImage i) {
      if (pictures_ == Unknown) pictures_ = i.isNull() ? No : Yes;
      Log("kwin: pictures of the screen, version %d: %s", version_, pictures_ == Yes ? "yes" : pictures_ == Refusal ? "not allowed" : "no");
      Changed();
    });
  });
}

namespace {
// Reads what KWin writes into the pipe, bit by bit, so that the circle does not stand still meanwhile.
struct Reading {
  QByteArray data;
  qsizetype at = 0;
  int fd = -1, width = 0, height = 0, stride = 0, format = 0;
  std::unique_ptr<QSocketNotifier> more;
  ~Reading() {
    more.reset();
    if (fd >= 0) close(fd);
  }
  QImage Picture() const {
    // The memory stays until the picture is gone.
    auto* keep = new QByteArray(data);
    return QImage(reinterpret_cast<const uchar*>(keep->constData()), width, height, stride, QImage::Format(format),
                  [](void* k) { delete static_cast<QByteArray*>(k); }, keep);
  }
};
}  // namespace

void Link::TakePicture(const std::string& window, const std::string& screen, std::function<void(QImage)> done) {
  int fd[2];
  if (!Here() || pipe2(fd, O_CLOEXEC | O_NONBLOCK)) return done(QImage());
  fcntl(fd[0], F_SETPIPE_SZ, 1 << 20);
  QVariantMap how{{"native-resolution", true}, {"include-cursor", false}, {"include-shadow", false}, {"include-decoration", true}};
  if (LeavesUsOut()) how["hide-caller-windows"] = true;
  QString method;
  QVariantList a;
  if (!window.empty()) method = "CaptureWindow", a << QString::fromStdString(window);
  else if (!screen.empty()) method = "CaptureScreen", a << QString::fromStdString(screen);
  else method = "CaptureArea", a << 0 << 0 << 1u << 1u;  // only to see whether it works
  a << how << QVariant::fromValue(QDBusUnixFileDescriptor(fd[1]));
  close(fd[1]);
  const auto r = std::make_shared<Reading>();
  r->fd = fd[0];
  Call(kShots, "/org/kde/KWin/ScreenShot2", kShots, method, a, [this, r, done](const QDBusMessage& m) {
    if (m.type() == QDBusMessage::ErrorMessage) {
      if (m.errorName().endsWith("NoAuthorized")) pictures_ = Refusal;
      Log("kwin: no picture (%s)", qPrintable(m.errorName()));
      return done(QImage());
    }
    const QVariantMap v = m.arguments().isEmpty() ? QVariantMap() : qdbus_cast<QVariantMap>(m.arguments()[0]);
    r->width = v["width"].toInt(), r->height = v["height"].toInt(), r->stride = v["stride"].toInt(), r->format = v["format"].toInt();
    const qint64 size = qint64(r->stride) * r->height;
    if (r->width <= 0 || size <= 0 || size > (1ll << 30) || r->stride < r->width * 4 || r->format <= 0 || r->format >= QImage::NImageFormats ||
        QImage::toPixelFormat(QImage::Format(r->format)).bitsPerPixel() != 32) {
      Log("kwin: a picture that cannot be read (%dx%d, %d)", r->width, r->height, r->format);
      return done(QImage());
    }
    r->data.resize(qsizetype(size));
    // KWin writes after the answer. It has a writer of its own, so there is no end of file before all of it is here.
    r->more = std::make_unique<QSocketNotifier>(r->fd, QSocketNotifier::Read);
    connect(r->more.get(), &QSocketNotifier::activated, this, [this, r, done, life = life_]() mutable {
      const auto end = [&](QImage i) {
        const auto keep = r;  // this function goes with the notifier
        const auto tell = done;
        const bool now = life == life_;
        r->more->setEnabled(false);
        r->more.release()->deleteLater();
        if (now) tell(i);
      };
      for (int round = 0; round < 4 && r->at < r->data.size(); ++round) {
        const ssize_t n = read(r->fd, r->data.data() + r->at, size_t(r->data.size() - r->at));
        if (n > 0) r->at += n;
        else if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        else return end(QImage());
      }
      if (r->at == r->data.size()) end(r->Picture());
    });
    QTimer::singleShot(3000, r->more.get(), [r] {  // it will not come any more; nobody waits for it either
      const auto keep = r;
      r->more.release()->deleteLater();
    });
  });
}
}  // namespace kwin
