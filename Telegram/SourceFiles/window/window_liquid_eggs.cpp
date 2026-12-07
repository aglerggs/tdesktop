/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "window/window_liquid_eggs.h"

#include "base/call_delayed.h"
#include "base/random.h"
#include "ui/effects/animations.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "window/window_session_controller.h"
#include "mainwindow.h"
#include "styles/style_window.h"

#include <QtCore/QPointer>

#include <array>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainterPath>

namespace Window::Liquid {
namespace {

constexpr auto kEggsProperty = "aglergramEggs";
constexpr auto kShakeWindow = crl::time(900);
constexpr auto kShakeCooldown = crl::time(8000);
constexpr auto kShakeAmplitude = 25;
constexpr auto kShakeTurns = 4;
constexpr auto kUserpicClicks = 5;
constexpr auto kUserpicClickWindow = crl::time(2500);
constexpr auto kPi = 3.14159265358979;

// A widget over a part of a parent that paints one effect and goes away.
class EffectOverlay final : public Ui::RpWidget {
public:
	using Paint = Fn<void(QPainter&, QSize, float64)>;

	EffectOverlay(
		not_null<QWidget*> parent,
		QRect geometry,
		crl::time duration,
		Paint paint,
		bool blockInput,
		Fn<void()> finished = nullptr)
	: RpWidget(parent)
	, _paint(std::move(paint))
	, _finished(std::move(finished)) {
		if (!blockInput) {
			setAttribute(Qt::WA_TransparentForMouseEvents);
		}
		setAttribute(Qt::WA_NoSystemBackground);
		setGeometry(geometry);
		show();
		raise();
		_animation.start([=](float64 value) {
			_progress = value;
			update();
			if (value >= 1.) {
				if (const auto onstack = _finished) {
					onstack();
				}
				deleteLater();
			}
		}, 0., 1., duration);
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		PainterHighQualityEnabler hq(p);
		_paint(p, size(), _progress);
	}

private:
	Paint _paint;
	Fn<void()> _finished;
	Ui::Animations::Simple _animation;
	float64 _progress = 0.;

};

[[nodiscard]] float64 EaseInOut(float64 t) {
	return 0.5 - 0.5 * std::cos(kPi * t);
}

[[nodiscard]] float64 Random(float64 from, float64 till) {
	return from + (till - from) * (base::RandomIndex(10001) / 10000.);
}

// 1. The Konami code: liquid glass shatters and flows back.

void ShatterGlass(not_null<SessionController*> controller) {
	const auto window = controller->widget();
	struct Shard {
		QPointF position;
		QPointF velocity;
		float64 angle = 0.;
		float64 spin = 0.;
		float64 size = 0.;
		float64 hue = 0.;
	};
	const auto size = window->size();
	auto shards = std::vector<Shard>();
	for (auto i = 0; i != 70; ++i) {
		shards.push_back({
			QPointF(Random(0, size.width()), Random(-40, size.height() / 3.)),
			QPointF(Random(-120, 120), Random(-260, 40)),
			Random(0, 360),
			Random(-400, 400),
			Random(10, 34),
			Random(0.5, 0.62),
		});
	}
	const auto duration = crl::time(2600);
	Ui::CreateChild<EffectOverlay>(
		window.get(),
		QRect(QPoint(), size),
		duration,
		[=](QPainter &p, QSize area, float64 progress) {
			const auto seconds = progress * duration / 1000.;
			// A flash and a wave of glass from the center.
			if (progress < 0.25) {
				p.fillRect(
					QRect(QPoint(), area),
					QColor(255, 255, 255, int(90 * (1. - progress * 4.))));
			}
			const auto center = QPointF(area.width() / 2., area.height() / 2.);
			const auto diagonal = std::hypot(area.width(), area.height());
			for (auto ring = 0; ring != 3; ++ring) {
				const auto local = progress * 1.6 - ring * 0.18;
				if (local <= 0. || local >= 1.) {
					continue;
				}
				const auto radius = local * diagonal * 0.6;
				p.setBrush(Qt::NoBrush);
				p.setPen(QPen(
					QColor(170, 220, 255, int(150 * (1. - local))),
					10. * (1. - local) + 2.));
				p.drawEllipse(center, radius, radius);
				p.setPen(QPen(
					QColor(255, 255, 255, int(200 * (1. - local))),
					1.5));
				p.drawEllipse(center, radius - 4., radius - 4.);
			}
			// Falling shards.
			const auto fade = (progress < 0.75)
				? 1.
				: (1. - (progress - 0.75) / 0.25);
			for (const auto &shard : shards) {
				const auto position = shard.position
					+ shard.velocity * seconds
					+ QPointF(0, 0.5 * 900. * seconds * seconds);
				if (position.y() > area.height() + 60) {
					continue;
				}
				p.save();
				p.translate(position);
				p.rotate(shard.angle + shard.spin * seconds);
				auto path = QPainterPath();
				const auto s = shard.size;
				path.moveTo(0, -s * 0.6);
				path.lineTo(s * 0.5, s * 0.4);
				path.lineTo(-s * 0.45, s * 0.3);
				path.closeSubpath();
				auto gradient = QLinearGradient(
					QPointF(-s / 2, -s / 2),
					QPointF(s / 2, s / 2));
				gradient.setColorAt(0., QColor(255, 255, 255, int(200 * fade)));
				auto tint = QColor::fromHsvF(shard.hue, 0.35, 1.);
				tint.setAlphaF(0.35 * fade);
				gradient.setColorAt(1., tint);
				p.setBrush(gradient);
				p.setPen(QPen(QColor(255, 255, 255, int(230 * fade)), 1.));
				p.drawPath(path);
				p.restore();
			}
		},
		false);
	controller->showToast(
		u"🫧 ↑↑↓↓←→←→BA! Жидкое стекло разбилось… и собралось обратно"_q);
}

// 6. Shaking the window: it wobbles like jelly.

void Wobble(not_null<SessionController*> controller) {
	const auto window = controller->widget();
	const auto frame = window->grab();
	const auto background = st::windowBg->c;
	Ui::CreateChild<EffectOverlay>(
		window.get(),
		QRect(QPoint(), window->size()),
		crl::time(1000),
		[=](QPainter &p, QSize area, float64 progress) {
			p.fillRect(QRect(QPoint(), area), background);
			const auto ratio = frame.devicePixelRatio();
			const auto strip = 12;
			const auto amplitude = 22. * (1. - progress);
			for (auto y = 0; y < area.height(); y += strip) {
				const auto phase = 2. * kPi * (y / float64(area.height())
					+ progress * 4.);
				const auto shift = amplitude * std::sin(phase);
				const auto height = std::min(strip, area.height() - y);
				p.drawPixmap(
					QRectF(shift, y, area.width(), height),
					frame,
					QRectF(0, y * ratio, area.width() * ratio, height * ratio));
			}
		},
		true);
	controller->showToast(u"🫨 Не тряси, я стеклянный!"_q);
}

class EggsFilter final : public QObject {
public:
	EggsFilter(
		not_null<QWidget*> window,
		not_null<SessionController*> controller)
	: QObject(window)
	, _window(window)
	, _controller(base::make_weak(controller)) {
		window->installEventFilter(this);
		qApp->installEventFilter(this);
	}

protected:
	bool eventFilter(QObject *object, QEvent *event) override {
		const auto type = event->type();
		if (type == QEvent::KeyPress) {
			key(object, static_cast<QKeyEvent*>(event));
		} else if (type == QEvent::Move && object == _window.get()) {
			moved();
		}
		return false;
	}

private:
	void key(QObject *object, QKeyEvent *e) {
		const auto widget = qobject_cast<QWidget*>(object);
		if (!widget
			|| widget->window() != _window->window()
			|| e->isAutoRepeat()) {
			return;
		}
		// The same event goes through several widgets: count it once.
		const auto stamp = std::make_pair(quint64(e->timestamp()), e->key());
		if (stamp == _lastKey) {
			return;
		}
		_lastKey = stamp;
		const auto step = Step(e);
		static constexpr auto code = std::array{
			'U', 'U', 'D', 'D', 'L', 'R', 'L', 'R', 'B', 'A',
		};
		if (step == code[_konami]) {
			if (++_konami == int(code.size())) {
				_konami = 0;
				if (const auto strong = _controller.get()) {
					ShatterGlass(strong);
				}
			}
		} else {
			_konami = (step == code[0]) ? 1 : 0;
		}
	}

	[[nodiscard]] static char Step(not_null<QKeyEvent*> e) {
		const auto native = e->nativeVirtualKey();
		switch (e->key()) {
		case Qt::Key_Up: return 'U';
		case Qt::Key_Down: return 'D';
		case Qt::Key_Left: return 'L';
		case Qt::Key_Right: return 'R';
		case Qt::Key_B: return 'B';
		case Qt::Key_A: return 'A';
		case 0x0418: return 'B'; // И on the Russian layout.
		case 0x0424: return 'A'; // Ф on the Russian layout.
		}
#ifdef Q_OS_WIN
		if (native == 0x42) {
			return 'B';
		} else if (native == 0x41) {
			return 'A';
		}
#endif // Q_OS_WIN
		Q_UNUSED(native);
		return 0;
	}

	void moved() {
		const auto now = crl::now();
		const auto x = _window->x();
		_moves.push_back({ now, x });
		while (!_moves.empty() && now - _moves.front().first > kShakeWindow) {
			_moves.erase(_moves.begin());
		}
		if (now - _lastShake < kShakeCooldown) {
			return;
		}
		// Count turns of direction with a real swing between them.
		auto turns = 0;
		auto direction = 0;
		auto extreme = _moves.front().second;
		for (const auto &[when, position] : _moves) {
			const auto delta = position - extreme;
			if (direction >= 0 && delta <= -kShakeAmplitude) {
				turns += (direction > 0) ? 1 : 0;
				direction = -1;
				extreme = position;
			} else if (direction <= 0 && delta >= kShakeAmplitude) {
				turns += (direction < 0) ? 1 : 0;
				direction = 1;
				extreme = position;
			} else if ((direction > 0 && position > extreme)
				|| (direction < 0 && position < extreme)) {
				extreme = position;
			}
		}
		if (turns >= kShakeTurns) {
			_lastShake = now;
			_moves.clear();
			if (const auto strong = _controller.get()) {
				Wobble(strong);
			}
		}
	}

	const not_null<QWidget*> _window;
	const base::weak_ptr<SessionController> _controller;
	std::pair<quint64, int> _lastKey;
	int _konami = 0;
	std::vector<std::pair<crl::time, int>> _moves;
	crl::time _lastShake = -kShakeCooldown;

};

// 9. Roshan.

struct RoshanState {
	int generation = 0;
	crl::time killed = 0;
};

RoshanState &Roshan() {
	static auto result = RoshanState();
	return result;
}

[[nodiscard]] QString FormatClock(crl::time ms) {
	const auto seconds = int(ms / 1000);
	return QString::number(seconds / 60)
		+ ':'
		+ QString::number(seconds % 60).rightJustified(2, '0');
}

} // namespace

void StartEggs(not_null<SessionController*> controller) {
	const auto window = controller->widget();
	if (window->property(kEggsProperty).toBool()) {
		return;
	}
	window->setProperty(kEggsProperty, true);
	new EggsFilter(window.get(), controller);
}

// 5. Do a barrel roll.
void DoBarrelRoll(not_null<SessionController*> controller) {
	const auto window = controller->widget();
	const auto frame = window->grab();
	const auto background = st::windowBg->c;
	Ui::CreateChild<EffectOverlay>(
		window.get(),
		QRect(QPoint(), window->size()),
		crl::time(1400),
		[=](QPainter &p, QSize area, float64 progress) {
			p.fillRect(QRect(QPoint(), area), background);
			const auto eased = EaseInOut(progress);
			const auto scale = 1. - 0.3 * std::sin(kPi * progress);
			p.translate(area.width() / 2., area.height() / 2.);
			p.rotate(360. * eased);
			p.scale(scale, scale);
			p.drawPixmap(
				QRectF(
					-area.width() / 2.,
					-area.height() / 2.,
					area.width(),
					area.height()),
				frame,
				QRectF(frame.rect()));
		},
		true);
}

void RoshanTimer(not_null<SessionController*> controller, bool reset) {
	auto &state = Roshan();
	const auto now = crl::now();
	const auto running = state.killed
		&& (now - state.killed < 11 * 60 * crl::time(1000));
	if (running && !reset) {
		const auto passed = now - state.killed;
		const auto minimum = 8 * 60 * crl::time(1000);
		controller->showToast(u"💀 Рошан убит "_q
			+ FormatClock(passed)
			+ u" назад. "_q
			+ ((passed < minimum)
				? (u"Может появиться через "_q
					+ FormatClock(minimum - passed))
				: u"Уже может стоять в логове!"_q));
		return;
	}
	const auto generation = ++state.generation;
	state.killed = now;
	controller->showToast(
		u"💀 Рошан убит! Аегис пропадёт через 5:00, респаун через 8–11 "
			"минут — напомню"_q,
		crl::time(5000));
	const auto weak = base::make_weak(controller);
	const auto remind = [=](int seconds, QString text) {
		base::call_delayed(seconds * crl::time(1000), [=] {
			if (Roshan().generation != generation) {
				return;
			} else if (const auto strong = weak.get()) {
				strong->showToast(text, crl::time(6000));
			}
		});
	};
	remind(4 * 60, u"🛡 Аегис пропадёт через минуту"_q);
	remind(5 * 60, u"🛡 Аегис исчез"_q);
	remind(7 * 60 + 30, u"⏳ Рошан может появиться через 30 секунд"_q);
	remind(8 * 60, u"🟡 Рошан может уже появиться (8:00)"_q);
	remind(11 * 60, u"🔴 Рошан точно в логове (11:00)"_q);
}

// 8. Five clicks on the userpic: it spins and jumps.
void TrackUserpicClicks(not_null<QWidget*> userpic) {
	struct Clicks {
		int count = 0;
		crl::time last = 0;
		bool spinning = false;
	};
	const auto clicks = std::make_shared<Clicks>();
	class Filter final : public QObject {
	public:
		Filter(QObject *parent, Fn<void()> pressed)
		: QObject(parent)
		, _pressed(std::move(pressed)) {
		}

	protected:
		bool eventFilter(QObject *object, QEvent *event) override {
			if (event->type() == QEvent::MouseButtonPress) {
				_pressed();
			}
			return false;
		}

	private:
		Fn<void()> _pressed;

	};
	const auto weak = QPointer<QWidget>(userpic.get());
	const auto handler = new Filter(userpic.get(), [=] {
		const auto widget = weak.data();
		const auto now = crl::now();
		if (!widget || clicks->spinning) {
			return;
		}
		clicks->count = (now - clicks->last < kUserpicClickWindow)
			? (clicks->count + 1)
			: 1;
		clicks->last = now;
		if (clicks->count < kUserpicClicks) {
			return;
		}
		clicks->count = 0;
		clicks->spinning = true;
		const auto parent = widget->parentWidget();
		if (!parent) {
			clicks->spinning = false;
			return;
		}
		const auto frame = widget->grab();
		const auto jump = 40;
		const auto margin = widget->width() / 2;
		const auto geometry = widget->geometry().marginsAdded(
			{ margin, jump + margin, margin, margin });
		const auto local = widget->geometry().translated(
			-geometry.topLeft());
		widget->setVisible(false);
		Ui::CreateChild<EffectOverlay>(
			parent,
			geometry.intersected(QRect(QPoint(), parent->size())),
			crl::time(1200),
			[=](QPainter &p, QSize area, float64 progress) {
				const auto bounce = std::abs(std::sin(2. * kPi * progress))
					* jump
					* (1. - progress);
				const auto center = QRectF(local).center()
					- QPointF(0, bounce);
				p.translate(center);
				p.rotate(720. * EaseInOut(progress));
				const auto squash = 1. + 0.12 * std::sin(4. * kPi * progress);
				p.scale(squash, 2. - squash);
				p.drawPixmap(
					QRectF(
						-local.width() / 2.,
						-local.height() / 2.,
						local.width(),
						local.height()),
					frame,
					QRectF(frame.rect()));
			},
			false,
			[=] {
				clicks->spinning = false;
				if (const auto widget = weak.data()) {
					widget->setVisible(true);
				}
			});
	});
	userpic->installEventFilter(handler);
}

} // namespace Window::Liquid
