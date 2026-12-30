// SPDX-License-Identifier: MIT
// What only KWin can do for LayerDesktop, all of it over D-Bus: the list of windows and the pointer (kwin_script.js, a small script
// inside KWin), a picture of the screen, and Esc as a global shortcut. The class sees by itself when KWin comes, goes or starts again.
// Nothing here waits, but for CleanUp and Settle. Read for Plasma 5.27 to 6.8; run with 5.27.
#pragma once
#include <QtCore/QTemporaryFile>
#include <QtCore/QTimer>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusVirtualObject>
#include <QtGui/QImage>

#include <map>
#include <memory>

#include "windows_qt.h"

class QDBusServiceWatcher;

namespace kwin {
// After a crash KWin would keep Esc for a program that is gone, and our script would go on. Gives Esc back and unloads the script.
// Waits for the answers, a second at most. Does nothing without KWin on the bus. Also at every start and end.
void CleanUp();

struct Window : WindowInfo {
  std::string id;  // for a picture of it
};
// What the script tells. False: not from our script.
bool Read(const QByteArray& json, std::vector<Window>* windows, std::map<std::string, QRectF>* areas);

class Link : public QDBusVirtualObject {
  Q_OBJECT

 public:
  class Host {
   public:
    virtual ~Host() = default;
    virtual void KWinChanged() = 0;  // one of Sees, TakesPictures, TakesEsc; or it has started again
    virtual void WindowsChanged() = 0;
    virtual void PointerAt(double x, double y) = 0;
    virtual void EscPressed() = 0;
  };
  explicit Link(Host& host);
  ~Link() override;
  void Settle(int ms);  // waits until it is known what works, not longer than that. For the start
  void Stop();          // gives everything back. Nothing is told after it

  bool Here() const { return !owner_.isEmpty(); }
  bool Sees() const { return sees_; }
  bool TakesPictures() const { return pictures_ == Yes; }
  bool Refused() const { return pictures_ == Refusal; }  // KWin says that we may not
  bool TakesEsc() const { return Here() && accel_ && !escFails_; }
  const std::vector<Window>& Windows() const { return windows_; }
  // Where panels leave room on this screen, empty if not known. By its name, or in Plasma 5 by its upper left corner.
  QRectF Area(const std::string& screen, double x, double y) const;

  void Follow(bool on);  // PointerAt from now on, at once and whenever it moves
  // While the key is down it is not given back: what is left of it (its repeats, its release) would go to the show.
  void TakeEsc(bool take, std::function<void()> done);

  // A picture of this window alone, or of this screen; done gets it later, or a null one. From version 5 of the interface on our own windows are
  // not in the picture of a screen: then it needs no window.
  bool LeavesUsOut() const { return version_ >= 5; }
  void TakePicture(const std::string& window, const std::string& screen, std::function<void(QImage)> done);

  QString introspect(const QString&) const override { return {}; }
  bool handleMessage(const QDBusMessage& m, const QDBusConnection& bus) override;

 private slots:
  void OwnerChanged(const QString& name, const QString& before, const QString& now);
  void Pressed(const QString& component, const QString& action, qlonglong time);
  void Released(const QString& component, const QString& action, qlonglong time);

 private:
  using Answer = std::function<void(const QDBusMessage&)>;
  void Call(const QString& service, const QString& path, const QString& face, const QString& method, const QVariantList& args, Answer answer);
  void Came();
  void Gone();
  void LoadScript(int left);
  void RunScript(int id, int way);
  void AskAboutPictures();
  bool HasNews() const { return saidFollow_ != follow_ || saidEsc_ != escOurs_ || !words_.isEmpty(); }
  void Say();  // to the script, if it asks and does not know it yet
  void EscUp();
  void FreeEsc(std::function<void()> done);
  void Changed();

  Host& host_;
  int life_ = 0;  // answers from before a new start of KWin do not count
  QString owner_;
  QDBusServiceWatcher* watcher_ = nullptr;

  std::unique_ptr<QTemporaryFile> script_;
  bool sees_ = false, loading_ = false, follow_ = false, saidFollow_ = false;
  QDBusMessage asking_;  // the script waits for this answer
  bool asks_ = false;
  QStringList words_;    // for the script, in this order
  QTimer patience_, deaf_;
  std::vector<Window> windows_;
  std::map<std::string, QRectF> areas_;

  int version_ = 0;
  enum { Unknown, Yes, No, Refusal } pictures_ = Unknown;
  bool accel_ = false, escFails_ = false, stopped_ = false;
  bool escDown_ = false, freeEsc_ = false;
  bool escOurs_ = false, saidEsc_ = false;  // the script gives it back should we all be killed
  std::vector<std::function<void()>> freed_;  // they wait for freeEsc_
  QTimer escStuck_;
};
}  // namespace kwin
