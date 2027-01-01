// SPDX-License-Identifier: MIT
// GNOME on Wayland: our extension inside GNOME Shell (linux/gnome-extension/) draws and sees, this side tells it what over D-Bus
// (io.github.naturian.Freelight.Shell1, listed in extension.js). All sizes are worked out here, with the code of the other systems, and
// the extension only gets numbers.
//
// GNOME switches it off when the screen is locked, and off and on again whenever it likes. It comes back knowing nothing. So everything it was
// told is kept here, and sent again as soon as its name is on the bus.
#pragma once
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QRect>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>

#include "../src/look.h"
#include "desktop.h"

class GnomeDesktop : public QObject, public Desktop {
  Q_OBJECT
 public:
  GnomeDesktop();
  ~GnomeDesktop() override { Stop(); }
  const char* Name() const override { return "gnome"; }
  bool Start(DesktopHost& host) override;
  void Stop() override;
  Abilities Can() const override;
  std::vector<Note> Notes() const override;
  std::vector<DisplayBox> Screens() const override { return boxes_; }
  std::vector<WindowInfo> Windows() const override { return windows_; }
  bool Pointer(double* x, double* y) override;
  bool AnimationsOn() const override { return animations_; }

  void SetLook(const Settings& s) override;
  void SetEffect(Effect e) override;
  void SetArea(Area a) override;
  void HideCursor(bool hide) override;
  void RefreshLens() override {}  // it is live
  void ClearInk() override;
  bool HasInk() const override { return ink_; }
  void Toast(const std::wstring& text) override;
  void ShowClock(const ClockView& v, int screen) override;
  void HideClock() override;
  void PointerTo(int screen) override;
  void KeepOn(int screen) override;
  bool IntoShow() override;
  void TakeEsc(bool take, std::function<void()> done) override;

  // One screen, as the extension lists them. GNOME itself knows of mirrored ones; they are only one for it.
  struct Screen {
    double x = 0, y = 0, w = 0, h = 0;  // on the stage
    double scale = 1;    // pixels per unit of the settings
    double perUnit = 1;  // pixels per unit of the stage
    bool main = false;
    double area[4] = {};  // not below a panel: x, y, w, h on the stage
  };
  // For the tests: what is sent and understood, without a bus.
  static QJsonObject LookFor(const OverlayParams& p, const std::vector<Screen>& screens);
  static std::vector<Screen> ScreensFrom(const QString& json);
  static std::vector<WindowInfo> WindowsFrom(const QString& json);

 private slots:
  void ExtensionScreens(const QString& json);
  void ExtensionWindows(const QString& json);
  void ExtensionAnimations(bool on);
  void ExtensionInk(bool there);
  void ExtensionClock(int x, int y);
  void ExtensionEscape();
  void ExtensionFailed();
  void OwnerChanged(const QString& name, const QString& before, const QString& now);
  void ExtensionState(const QString& uuid, const QVariantMap& info);

 private:
  enum class State {
    Asking,   // not known yet, or it went a moment ago and may be back at once
    Works,
    Silent,   // it is there, but does not answer us, perhaps because another program uses it. We go on asking
    Failed,   // it says so itself
    Missing,  // not installed
    Unknown,  // installed, but GNOME has not looked since
    Off,      // the user has switched it off, or never on
    Unfit,    // GNOME does not want it: another version, or it did not start
    Paused,   // GNOME has switched it off for a while: the screen is locked
  };

  void Tell(const char* method, const QVariantList& args = {}, std::function<void(const QDBusMessage&)> answer = nullptr);
  void Ask(const QDBusMessage& m, std::function<void(const QDBusMessage&)> answer, int limit);
  void Greet(bool wait);
  void Greeted(const QDBusMessage& m);
  void Lost();
  void AskGnome();
  void AskSoon();
  void SwitchOn();
  void Set(State s);
  void NewScreens(const std::vector<Screen>& screens, bool wait);
  void TakeScreens(const QDBusMessage& m);
  void TellAll();
  void TellLook();
  void TellClock();
  void TellPresenter();

  DesktopHost* host_ = nullptr;
  QDBusConnection bus_;
  State state_ = State::Asking;
  bool user_ = true;  // GNOME runs extensions at all
  bool old_ = false;  // GNOME still runs the extension from before an update
  bool animations_ = true, escFree_ = true;
  bool greeted_ = false;  // it has answered, only the screens are still to come
  int tries_ = 0, round_ = 0, asked_ = 0, errors_ = 0;
  std::vector<Screen> screens_, coming_;
  std::vector<DisplayBox> boxes_;
  std::vector<WindowInfo> windows_;

  // What we were told last.
  OverlayParams look_;
  Effect effect_ = Effect::None;
  Area area_ = Area::None;
  int keep_ = -1;
  bool hide_ = false, esc_ = false;
  bool ink_ = false;
  int wiping_ = 0;  // ClearInk is on its way: what is told about the ink until then is old
  ClockView clock_;
  int clockOn_ = -1;
  QString toldLook_, toldClock_;  // so as not to say it twice
  QVariantList toldPresenter_;
};
