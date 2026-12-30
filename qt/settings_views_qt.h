// SPDX-License-Identifier: MIT
// The parts of the settings window that Qt has no control for: pictures of the effects and of the remote, colours, switches, a
// choice of few in one row, the breathing circle, the field that waits for a key. They take their colours from the palette of the
// user and grow with the font. Everything else in the window is an ordinary widget.
#pragma once
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QSlider>

#include "../src/demo.h"
#include "settings_qt.h"

inline QString Qs(const std::wstring& t) { return QString::fromStdWString(t); }
QColor Rgb(uint32_t rgb, double alpha = 1);

// The colours of the user, and what follows from them.
struct Tint {
  explicit Tint(const QWidget* w);
  QColor back, text, soft, faint;  // the window; its text, explanations, what is only hinted at
  QColor card, edge;               // the box behind related settings, and its lines
  QColor accent, onAccent;
  QColor good, warn;
  bool dark;
};
double Zoom(const QWidget* w);  // everything is drawn for a font of 13 pixels
QFont Small(const QWidget* w);
QFont Strong(const QWidget* w);
QFont Digits(QFont f);          // all of them equally wide, where the font can do that

enum class Sign { Good, Warn, Search, Info };
void DrawSign(QPainter& p, QRectF r, Sign s, const Tint& t);
class SignView : public QWidget {  // a small round sign beside a text
 public:
  explicit SignView(double size);
  void Set(Sign s);

 protected:
  void paintEvent(QPaintEvent*) override;
  Sign sign_ = Sign::Good;
};

// What a press is set to, as a small picture: beside its list, and in there.
void DrawPicture(QPainter& p, const QRectF& r, const demo::What& w, const Settings& s, const Tint& t);
class PictureView : public QWidget {
 public:
  explicit PictureView(const Settings& s);
  void Set(const demo::What& w);

 protected:
  void paintEvent(QPaintEvent*) override;
  const Settings& s_;
  demo::What what_;
};

// The rounded box behind related settings.
class Card : public QWidget {
 public:
  using QWidget::QWidget;

 protected:
  void paintEvent(QPaintEvent*) override;
};
class Line : public QWidget {  // between its rows
 public:
  Line();

 protected:
  void paintEvent(QPaintEvent*) override;
};

// One of several, of which one is chosen. Screen readers call it a radio button, the arrow keys go from one to the next.
class Choice : public QAbstractButton {
 public:
  Choice();
  QSize minimumSizeHint() const override { return sizeHint(); }

 protected:
  void Ring(QPainter& p, const QRectF& r, double radius);  // it has the keyboard
  bool event(QEvent* e) override;
  QList<Choice*> Row() const;  // this one and those beside it
};

class PaneTab : public Choice {  // a page of the window
 public:
  explicit PaneTab(int pane);
  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;  // narrower, for a large font on a small screen

 protected:
  void paintEvent(QPaintEvent*) override;
  const int pane_;
};

class Tile : public Choice {  // an effect: a small picture of what it does to a slide, and its name
 public:
  explicit Tile(Effect e);
  void Colours(uint32_t laser, uint32_t pen);
  QSize sizeHint() const override;

 protected:
  void paintEvent(QPaintEvent*) override;
  const Effect effect_;
  uint32_t laser_ = 0, pen_ = 0;
};

class Swatch : public Choice {
 public:
  explicit Swatch(uint32_t rgb) : rgb_(rgb) {}
  QSize sizeHint() const override;

 protected:
  void paintEvent(QPaintEvent*) override;
  const uint32_t rgb_;
};

// A few choices in one row.
class Segments : public QWidget {
 public:
  Segments(const std::vector<std::wstring>& names, const std::wstring& label, bool equal);
  int Chosen() const;
  void Choose(int i);
  QAbstractButton* At(int i) const { return parts_[size_t(i)]; }
  int Count() const { return int(parts_.size()); }
  std::function<void(int)> chosen;  // by the user

 protected:
  void paintEvent(QPaintEvent*) override;
  std::vector<QAbstractButton*> parts_;
};

class Switch : public QCheckBox {
 public:
  Switch();
  QSize sizeHint() const override;
  QSize minimumSizeHint() const override { return sizeHint(); }

 protected:
  void paintEvent(QPaintEvent*) override;
  bool hitButton(const QPoint& p) const override { return rect().contains(p); }
};

// Goes where it is clicked, and tells while the mouse holds it. The wheel is for the page.
class Slider : public QSlider {
 public:
  Slider() : QSlider(Qt::Horizontal) {}

 protected:
  void mousePressEvent(QMouseEvent* e) override;
  void wheelEvent(QWheelEvent* e) override;
};

// The list must not be taken away while it is open. Only in there the entries have pictures.
class Menu : public QComboBox {
 public:
  std::function<void(bool)> open;
  std::function<void(QPainter& p, const QRectF& r, int i)> picture;
  void showPopup() override;

 protected:
  void initStyleOption(QStyleOptionComboBox* o) const override;
  void Pictures(bool on);
  void wheelEvent(QWheelEvent* e) override;
  bool eventFilter(QObject* o, QEvent* e) override;
  bool open_ = false;
};

// The remote as seen from above. What is pressed lights up; a click chooses which button to set up. Or a demo of one press, and
// below it a small screen with what that does.
class RemoteView : public QLabel {
 public:
  RemoteView(QtUiHost* host, Model model, int key);
  void Look();                  // has anything changed?
  int KeyAt(QPointF p) const;   // -1 = none
  int PartAt(QPointF p) const;  // the same, but back and next apart: highlight, back, next, action
  // Nothing: no demo. told: a real press did it, so the drawing shows the real buttons. shake: it vibrates, that far to the side.
  void Show(const demo::What& w, const demo::Frame& f = {}, bool told = false, double shake = 0);
  const demo::What& Shown() const { return what_; }
  QRectF Screen() const;        // where the small one is
  std::function<void(int)> picked;
  QSize sizeHint() const override;
  QSize minimumSizeHint() const override { return sizeHint(); }

 protected:
  void paintEvent(QPaintEvent*) override;
  void mouseReleaseEvent(QMouseEvent* e) override;
  void mouseMoveEvent(QMouseEvent* e) override;
  void DrawRemote(QPainter& p, const Tint& t) const;
  QRectF Body() const;
  std::vector<QRectF> Keys() const;  // highlight, back, next, action
  void Say();                        // to screen readers
  QtUiHost* const host_;
  const Model model_;
  const int key_;  // the button whose settings are shown
  LPARAM now_ = 0;
  bool on_ = false;
  demo::What what_;
  demo::Frame frame_;
  bool told_ = false;
  double shake_ = 0;
};

class BreathView : public QWidget {
 public:
  BreathView();
  void Set(double ms);  // into the exercise, < 0 = off

 protected:
  void paintEvent(QPaintEvent*) override;
  double ms_ = -1;
};

// Waits for a key combination.
class Recorder : public QLabel {
 public:
  Recorder();
  std::function<void(const QKeyEvent&, bool altGr)> pressed;
  std::function<void()> left;  // the keyboard is needed elsewhere
  QSize sizeHint() const override;
  QSize minimumSizeHint() const override { return sizeHint(); }

 protected:
  bool event(QEvent* e) override;
  void focusOutEvent(QFocusEvent* e) override;
  void paintEvent(QPaintEvent*) override;
  Qt::KeyboardModifiers mods_;
  bool altGr_ = false;
};

class Elided : public QLabel {  // ends in … where there is no room
 public:
  using QLabel::QLabel;
  QSize minimumSizeHint() const override { return {40, QLabel::minimumSizeHint().height()}; }

 protected:
  void paintEvent(QPaintEvent*) override;
};
