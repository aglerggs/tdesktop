/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "window/window_liquid_fun.h"

#include "window/window_liquid_plugins.h"
#include "base/algorithm.h"
#include "base/call_delayed.h"
#include "base/timer.h"
#include "data/data_liquid_store.h"
#include "data/data_user.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/abstract_button.h"
#include "ui/effects/animations.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"
#include "mainwindow.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QUrlQuery>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainterPath>
#include <QtGui/QScreen>
#include <QtGui/QShortcut>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Window::Liquid {
namespace {

constexpr auto kDrawingProperty = "aglergramDrawing";
constexpr auto kMantaDuration = crl::time(15000);
constexpr auto kMantaSplit = crl::time(450);
constexpr auto kMantaFade = crl::time(550);
constexpr auto kMantaRefresh = crl::time(250);
constexpr auto kWeatherKey = "weather";
constexpr auto kWeatherHintKey = "weatherHinted";

// Drawing over the window.

class DrawOverlay final : public Ui::RpWidget {
public:
	explicit DrawOverlay(not_null<QWidget*> window);

	void setDrawing(bool drawing);
	[[nodiscard]] bool drawing() const {
		return _drawing;
	}
	void clear();

protected:
	bool eventFilter(QObject *object, QEvent *event) override;
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;

private:
	struct Stroke {
		std::vector<QPointF> points;
		float64 hue = 0.;
	};

	void paintStroke(QPainter &p, const Stroke &stroke, int from = 1) const;
	void redrawCanvas();
	void finishStroke();
	void undo();
	void refreshVisibility();
	[[nodiscard]] QRect hintRect() const;

	const not_null<QWidget*> _window;
	std::vector<Stroke> _strokes;
	std::optional<Stroke> _current;
	QImage _canvas;
	bool _drawing = false;
	float64 _hue = 0.;

};

DrawOverlay::DrawOverlay(not_null<QWidget*> window)
: RpWidget(window)
, _window(window) {
	setAttribute(Qt::WA_TransparentForMouseEvents);
	setAttribute(Qt::WA_NoSystemBackground);
	setFocusPolicy(Qt::StrongFocus);
	setGeometry(QRect(QPoint(), window->size()));
	window->installEventFilter(this);
	hide();
}

bool DrawOverlay::eventFilter(QObject *object, QEvent *event) {
	if (object == _window.get()) {
		const auto type = event->type();
		if (type == QEvent::Resize) {
			setGeometry(QRect(QPoint(), _window->size()));
			redrawCanvas();
		} else if (type == QEvent::ChildAdded
			|| type == QEvent::ChildPolished) {
			crl::on_main(this, [=] {
				if (isVisible()) {
					raise();
				}
			});
		}
	}
	return false;
}

void DrawOverlay::setDrawing(bool drawing) {
	if (_drawing == drawing) {
		return;
	}
	_drawing = drawing;
	if (!drawing && _current) {
		finishStroke();
	}
	setAttribute(Qt::WA_TransparentForMouseEvents, !drawing);
	setCursor(drawing ? Qt::CrossCursor : style::cur_default);
	refreshVisibility();
	if (drawing) {
		setFocus();
	}
	update();
}

void DrawOverlay::clear() {
	_strokes.clear();
	_current.reset();
	redrawCanvas();
	refreshVisibility();
	update();
}

void DrawOverlay::refreshVisibility() {
	const auto visible = _drawing || !_strokes.empty() || _current;
	setVisible(visible);
	if (visible) {
		raise();
	}
}

void DrawOverlay::undo() {
	if (_strokes.empty()) {
		return;
	}
	_strokes.pop_back();
	redrawCanvas();
	refreshVisibility();
	update();
}

void DrawOverlay::paintStroke(
		QPainter &p,
		const Stroke &stroke,
		int from) const {
	const auto count = int(stroke.points.size());
	if (count == 1 && from <= 1) {
		// A single click leaves a dot.
		const auto color = QColor::fromHsvF(stroke.hue, 0.7, 1.);
		auto glow = color;
		glow.setAlphaF(0.25);
		p.setPen(Qt::NoPen);
		p.setBrush(glow);
		p.drawEllipse(stroke.points.front(), 8., 8.);
		p.setBrush(color);
		p.drawEllipse(stroke.points.front(), 3., 3.);
		return;
	}
	// Like the cursor trail of osu!: a soft glow, a neon core, a white center.
	for (auto i = std::max(from, 1); i < count; ++i) {
		const auto &a = stroke.points[i - 1];
		const auto &b = stroke.points[i];
		const auto hue = std::fmod(stroke.hue + i * 0.004, 1.);
		const auto color = QColor::fromHsvF(hue, 0.75, 1.);
		auto glow = color;
		glow.setAlphaF(0.22);
		p.setPen(QPen(glow, 14., Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.drawLine(a, b);
		p.setPen(QPen(color, 5., Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.drawLine(a, b);
		p.setPen(QPen(
			QColor(255, 255, 255, 200),
			1.6,
			Qt::SolidLine,
			Qt::RoundCap,
			Qt::RoundJoin));
		p.drawLine(a, b);
	}
}

void DrawOverlay::redrawCanvas() {
	const auto ratio = devicePixelRatioF();
	const auto pixels = (QSizeF(size()) * ratio).toSize();
	if (pixels.isEmpty()) {
		_canvas = QImage();
		return;
	}
	if (_canvas.size() != pixels) {
		_canvas = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
		_canvas.setDevicePixelRatio(ratio);
	}
	_canvas.fill(Qt::transparent);
	auto p = QPainter(&_canvas);
	PainterHighQualityEnabler hq(p);
	for (const auto &stroke : _strokes) {
		paintStroke(p, stroke);
	}
}

void DrawOverlay::finishStroke() {
	if (!_current) {
		return;
	}
	_strokes.push_back(std::move(*_current));
	_current.reset();
	if (_canvas.isNull()) {
		redrawCanvas();
	} else {
		auto p = QPainter(&_canvas);
		PainterHighQualityEnabler hq(p);
		paintStroke(p, _strokes.back());
	}
	update();
}

QRect DrawOverlay::hintRect() const {
	const auto w = std::min(width() - 24, 560);
	return QRect((width() - w) / 2, 12, w, 34);
}

void DrawOverlay::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	if (!_canvas.isNull()) {
		p.drawImage(0, 0, _canvas);
	}
	PainterHighQualityEnabler hq(p);
	if (_current) {
		paintStroke(p, *_current);
	}
	if (_drawing) {
		const auto rect = hintRect();
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(0, 0, 0, 160));
		p.drawRoundedRect(rect, rect.height() / 2., rect.height() / 2.);
		p.setPen(QColor(255, 255, 255));
		p.setFont(st::normalFont);
		p.drawText(
			rect,
			Qt::AlignCenter,
			u"✏️ ЛКМ — рисовать · ПКМ — отменить · Del — стереть · "
				"Esc — готово"_q);
	}
}

void DrawOverlay::mousePressEvent(QMouseEvent *e) {
	if (!_drawing) {
		return;
	}
	if (e->button() == Qt::RightButton) {
		undo();
	} else if (e->button() == Qt::LeftButton) {
		_hue = std::fmod(_hue + 0.17, 1.);
		_current = Stroke{ { e->position() }, _hue };
		update();
	}
}

void DrawOverlay::mouseMoveEvent(QMouseEvent *e) {
	if (!_current) {
		return;
	}
	const auto position = e->position();
	auto &points = _current->points;
	if (QLineF(points.back(), position).length() < 1.5) {
		return;
	}
	const auto last = points.back();
	points.push_back(position);
	const auto margin = 12;
	update(QRectF(last, position).normalized().toAlignedRect().marginsAdded(
		{ margin, margin, margin, margin }));
}

void DrawOverlay::mouseReleaseEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		finishStroke();
	}
}

void DrawOverlay::keyPressEvent(QKeyEvent *e) {
	if (!_drawing) {
		return RpWidget::keyPressEvent(e);
	}
	if (e->key() == Qt::Key_Escape) {
		setDrawing(false);
	} else if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) {
		clear();
	} else if (e->key() == Qt::Key_Z
		&& (e->modifiers() & Qt::ControlModifier)) {
		undo();
	}
}

[[nodiscard]] DrawOverlay *FindOverlay(not_null<QWidget*> window) {
	// findChild() needs Q_OBJECT, these classes have none.
	for (const auto child : window->children()) {
		if (const auto overlay = dynamic_cast<DrawOverlay*>(child)) {
			return overlay;
		}
	}
	return nullptr;
}

[[nodiscard]] not_null<DrawOverlay*> EnsureOverlay(
		not_null<QWidget*> window) {
	if (const auto existing = FindOverlay(window)) {
		return existing;
	}
	return Ui::CreateChild<DrawOverlay>(window.get());
}

// Manta Style.

class Illusion final : public QWidget {
public:
	Illusion(QWidget *owner, QPixmap frame)
	: QWidget(
		owner,
		Qt::Tool
			| Qt::FramelessWindowHint
			| Qt::WindowDoesNotAcceptFocus
			| Qt::NoDropShadowWindowHint)
	, _frame(std::move(frame)) {
		setAttribute(Qt::WA_ShowWithoutActivating);
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAttribute(Qt::WA_DeleteOnClose);
	}

	void setFrame(QPixmap frame) {
		_frame = std::move(frame);
		update();
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		p.setRenderHint(QPainter::SmoothPixmapTransform);
		p.drawPixmap(rect(), _frame);
		// Illusions are a little blue and glowing, like in the game.
		p.fillRect(rect(), QColor(40, 120, 255, 64));
		p.setPen(QPen(QColor(120, 200, 255, 220), 3.));
		p.setBrush(Qt::NoBrush);
		p.drawRect(QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5));
	}

private:
	QPixmap _frame;

};

class MantaCast final : public QObject {
public:
	explicit MantaCast(not_null<QWidget*> window);
	~MantaCast();

	[[nodiscard]] static MantaCast *Find(not_null<QWidget*> window);
	[[nodiscard]] crl::time remaining() const {
		return std::max(_started + kMantaDuration - crl::now(), crl::time(0));
	}

private:
	void refresh();
	void layout(float64 progress);
	void dispel();

	const not_null<QWidget*> _window;
	std::array<QPointer<Illusion>, 2> _illusions;
	std::array<QRect, 2> _targets;
	QRect _start;
	crl::time _started = 0;
	bool _scaled = false;
	Ui::Animations::Simple _split;
	Ui::Animations::Simple _fade;
	base::Timer _refresh;
	base::Timer _end;

};

MantaCast::MantaCast(not_null<QWidget*> window)
: QObject(window)
, _window(window)
, _refresh([=] { refresh(); })
, _end([=] { dispel(); }) {
	setObjectName(u"aglergramManta"_q);
	_started = crl::now();
	_start = window->geometry();
	const auto screen = window->screen();
	const auto available = screen
		? screen->availableGeometry()
		: _start;
	const auto gap = 16;
	const auto size = _start.size();
	auto left = QRect(
		QPoint(_start.x() - size.width() - gap, _start.y()),
		size);
	auto right = QRect(
		QPoint(_start.x() + size.width() + gap, _start.y()),
		size);
	left.moveLeft(std::max(left.x(), available.x()));
	right.moveLeft(std::min(right.x(), available.x() + available.width()
		- size.width()));
	const auto visibleLeft = _start.x() - left.x();
	const auto visibleRight = right.x() - _start.x();
	// A maximized window leaves no room on the sides: then the
	// illusions are smaller copies flying over the window.
	_scaled = (visibleLeft < size.width() / 4)
		|| (visibleRight < size.width() / 4);
	if (_scaled) {
		const auto small = (QSizeF(size) * 0.42).toSize();
		const auto top = _start.y() + (size.height() - small.height()) / 2;
		left = QRect(QPoint(_start.x() + size.width() / 20, top), small);
		right = QRect(
			QPoint(
				_start.x() + size.width() - size.width() / 20 - small.width(),
				top),
			small);
	}
	_targets = { left, right };

	const auto frame = window->grab();
	for (auto &illusion : _illusions) {
		// Unowned illusions can go behind the original window.
		illusion = new Illusion(_scaled ? window.get() : nullptr, frame);
		illusion->setGeometry(_start);
		illusion->show();
	}
	if (!_scaled) {
		window->raise();
		window->activateWindow();
	}
	_split.start([=](float64 value) {
		layout(value);
	}, 0., 1., kMantaSplit, anim::easeOutBack);
	_refresh.callEach(kMantaRefresh);
	_end.callOnce(kMantaDuration);
}

MantaCast::~MantaCast() {
	for (const auto &illusion : _illusions) {
		if (illusion) {
			illusion->close();
		}
	}
}

MantaCast *MantaCast::Find(not_null<QWidget*> window) {
	for (const auto child : window->children()) {
		if (const auto cast = dynamic_cast<MantaCast*>(child)) {
			return cast;
		}
	}
	return nullptr;
}

void MantaCast::refresh() {
	if (_window->isMinimized() || !_window->isVisible()) {
		return;
	}
	const auto frame = _window->grab();
	for (const auto &illusion : _illusions) {
		if (illusion) {
			illusion->setFrame(frame);
		}
	}
}

void MantaCast::layout(float64 progress) {
	const auto mix = [&](int a, int b) {
		return int(base::SafeRound(a + (b - a) * progress));
	};
	for (auto i = 0; i != 2; ++i) {
		if (const auto illusion = _illusions[i].data()) {
			const auto &to = _targets[i];
			illusion->setGeometry(
				mix(_start.x(), to.x()),
				mix(_start.y(), to.y()),
				std::max(mix(_start.width(), to.width()), 1),
				std::max(mix(_start.height(), to.height()), 1));
		}
	}
}

void MantaCast::dispel() {
	_refresh.cancel();
	_fade.start([=](float64 value) {
		for (auto i = 0; i != 2; ++i) {
			if (const auto illusion = _illusions[i].data()) {
				illusion->setWindowOpacity(value);
				// Shrink to the center while fading: a "poof".
				const auto &to = _targets[i];
				const auto scale = 0.85 + 0.15 * value;
				const auto w = int(to.width() * scale);
				const auto h = int(to.height() * scale);
				illusion->setGeometry(
					to.x() + (to.width() - w) / 2,
					to.y() + (to.height() - h) / 2,
					std::max(w, 1),
					std::max(h, 1));
			}
		}
		if (value <= 0.) {
			deleteLater();
		}
	}, 1., 0., kMantaFade);
}

class MantaButton final : public Ui::AbstractButton {
public:
	explicit MantaButton(QWidget *parent)
	: AbstractButton(parent) {
		resize(36, 36);
		setPointerCursor(true);
		setToolTip(u"Manta Style"_q);
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		PainterHighQualityEnabler hq(p);
		const auto over = isOver() ? 1. : 0.;
		const auto center = QPointF(width() / 2., height() / 2.);
		// An original icon: one bright diamond splitting into two ghosts.
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(40, 110, 220, int(40 + 40 * over)));
		p.drawEllipse(center, 17., 17.);
		const auto diamond = [&](QPointF c, float64 r) {
			auto path = QPainterPath();
			path.moveTo(c.x(), c.y() - r);
			path.lineTo(c.x() + r * 0.62, c.y());
			path.lineTo(c.x(), c.y() + r);
			path.lineTo(c.x() - r * 0.62, c.y());
			path.closeSubpath();
			return path;
		};
		const auto shift = 7. + 1.5 * over;
		for (const auto dx : { -shift, shift }) {
			p.setBrush(QColor(110, 190, 255, 120));
			p.drawPath(diamond(center + QPointF(dx, 1.5), 8.));
		}
		auto gradient = QLinearGradient(
			center - QPointF(0, 11),
			center + QPointF(0, 11));
		gradient.setColorAt(0., QColor(190, 235, 255));
		gradient.setColorAt(1., QColor(40, 120, 255));
		p.setBrush(gradient);
		p.drawPath(diamond(center, 11.));
		p.setBrush(QColor(255, 255, 255, 220));
		p.drawEllipse(center + QPointF(0, -4.), 1.6, 1.6);
	}

	void onStateChanged(State was, StateChangeSource source) override {
		update();
	}

};

// Weather.

[[nodiscard]] QNetworkAccessManager &Network(bool direct) {
	static auto proxied = QNetworkAccessManager();
	static auto plain = [] {
		auto result = std::make_unique<QNetworkAccessManager>();
		result->setProxy(QNetworkProxy::NoProxy);
		return result;
	}();
	return direct ? *plain : proxied;
}

void FetchJson(
		const QUrl &url,
		Fn<void(QJsonObject)> done,
		bool direct = true) {
	auto request = QNetworkRequest(url);
	request.setRawHeader("User-Agent", "aglergram");
	request.setTransferTimeout(15000);
	const auto reply = Network(direct).get(request);
	QObject::connect(reply, &QNetworkReply::finished, [=] {
		reply->deleteLater();
		if (reply->error() != QNetworkReply::NoError) {
			if (direct) {
				FetchJson(url, done, false);
			} else {
				done(QJsonObject());
			}
			return;
		}
		done(QJsonDocument::fromJson(reply->readAll()).object());
	});
}

struct WeatherPlace {
	QString name;
	double latitude = 0.;
	double longitude = 0.;
};

[[nodiscard]] std::optional<WeatherPlace> SavedPlace() {
	const auto object = Data::LiquidStore::Value(
		QString::fromLatin1(kWeatherKey)).toObject();
	const auto name = object.value(u"name"_q).toString();
	if (name.isEmpty()) {
		return std::nullopt;
	}
	return WeatherPlace{
		name,
		object.value(u"lat"_q).toDouble(),
		object.value(u"lon"_q).toDouble(),
	};
}

void SavePlace(const WeatherPlace &place) {
	Data::LiquidStore::SetValue(
		QString::fromLatin1(kWeatherKey),
		QJsonObject{
			{ u"name"_q, place.name },
			{ u"lat"_q, place.latitude },
			{ u"lon"_q, place.longitude },
		});
}

void FindPlace(
		const QString &city,
		Fn<void(std::optional<WeatherPlace>)> done) {
	auto url = QUrl(u"https://geocoding-api.open-meteo.com/v1/search"_q);
	auto query = QUrlQuery();
	query.addQueryItem(u"name"_q, city);
	query.addQueryItem(u"count"_q, u"1"_q);
	query.addQueryItem(u"language"_q, u"ru"_q);
	url.setQuery(query);
	FetchJson(url, [=](QJsonObject object) {
		const auto list = object.value(u"results"_q).toArray();
		if (list.isEmpty()) {
			done(std::nullopt);
			return;
		}
		const auto first = list.at(0).toObject();
		done(WeatherPlace{
			first.value(u"name"_q).toString(),
			first.value(u"latitude"_q).toDouble(),
			first.value(u"longitude"_q).toDouble(),
		});
	});
}

struct WeatherInfo {
	int temperature = 0;
	int high = 0;
	int low = 0;
	int wind = 0;
	int code = 0;
};

[[nodiscard]] std::pair<QString, QString> DescribeCode(int code) {
	switch (code) {
	case 0: return { u"☀️"_q, u"ясно"_q };
	case 1: return { u"🌤"_q, u"в основном ясно"_q };
	case 2: return { u"⛅"_q, u"переменная облачность"_q };
	case 3: return { u"☁️"_q, u"пасмурно"_q };
	case 45:
	case 48: return { u"🌫"_q, u"туман"_q };
	case 51:
	case 53:
	case 55: return { u"🌦"_q, u"морось"_q };
	case 56:
	case 57: return { u"🌧"_q, u"ледяная морось"_q };
	case 61: return { u"🌧"_q, u"небольшой дождь"_q };
	case 63: return { u"🌧"_q, u"дождь"_q };
	case 65: return { u"🌧"_q, u"сильный дождь"_q };
	case 66:
	case 67: return { u"🌧"_q, u"ледяной дождь"_q };
	case 71: return { u"🌨"_q, u"небольшой снег"_q };
	case 73: return { u"🌨"_q, u"снег"_q };
	case 75: return { u"🌨"_q, u"сильный снег"_q };
	case 77: return { u"🌨"_q, u"снежная крупа"_q };
	case 80:
	case 81:
	case 82: return { u"🌦"_q, u"ливень"_q };
	case 85:
	case 86: return { u"🌨"_q, u"снегопад"_q };
	case 95: return { u"⛈"_q, u"гроза"_q };
	case 96:
	case 99: return { u"⛈"_q, u"гроза с градом"_q };
	}
	return { u"🌡"_q, QString() };
}

[[nodiscard]] QString Degrees(int value) {
	return ((value > 0) ? u"+"_q : QString())
		+ QString::number(value)
		+ u"°"_q;
}

[[nodiscard]] QString Wish(const WeatherInfo &info) {
	const auto code = info.code;
	const auto rain = (code >= 51 && code <= 67) || (code >= 80 && code <= 82);
	const auto snow = (code >= 71 && code <= 77) || code == 85 || code == 86;
	if (code >= 95) {
		return u"Гроза — лучше переждать дома ⚡"_q;
	} else if (rain) {
		return u"Не забудь зонт ☂️"_q;
	} else if (snow) {
		return u"Одевайся теплее и осторожнее на дороге ❄️"_q;
	} else if (info.temperature <= -5) {
		return u"Холодно — шапка и шарф обязательны 🧣"_q;
	} else if (info.temperature >= 28) {
		return u"Жарко — пей побольше воды 💧"_q;
	} else if (code <= 1) {
		return u"Отличный день, чтобы выйти на улицу 🌿"_q;
	}
	return u"Пусть всё получится ✨"_q;
}

[[nodiscard]] QString Greeting() {
	const auto hour = QTime::currentTime().hour();
	if (hour < 5) {
		return u"Доброй ночи"_q;
	} else if (hour < 12) {
		return u"Доброе утро"_q;
	} else if (hour < 18) {
		return u"Добрый день"_q;
	}
	return u"Добрый вечер"_q;
}

void FetchWeather(
		const WeatherPlace &place,
		Fn<void(std::optional<WeatherInfo>)> done) {
	auto url = QUrl(u"https://api.open-meteo.com/v1/forecast"_q);
	auto query = QUrlQuery();
	query.addQueryItem(u"latitude"_q, QString::number(place.latitude, 'f', 4));
	query.addQueryItem(
		u"longitude"_q,
		QString::number(place.longitude, 'f', 4));
	query.addQueryItem(
		u"current"_q,
		u"temperature_2m,weather_code,wind_speed_10m"_q);
	query.addQueryItem(
		u"daily"_q,
		u"temperature_2m_max,temperature_2m_min"_q);
	query.addQueryItem(u"wind_speed_unit"_q, u"ms"_q);
	query.addQueryItem(u"forecast_days"_q, u"1"_q);
	query.addQueryItem(u"timezone"_q, u"auto"_q);
	url.setQuery(query);
	FetchJson(url, [=](QJsonObject object) {
		const auto current = object.value(u"current"_q).toObject();
		if (current.isEmpty()) {
			done(std::nullopt);
			return;
		}
		const auto daily = object.value(u"daily"_q).toObject();
		const auto first = [&](const QString &key, double fallback) {
			const auto list = daily.value(key).toArray();
			return list.isEmpty() ? fallback : list.at(0).toDouble();
		};
		const auto temperature = current.value(
			u"temperature_2m"_q).toDouble();
		done(WeatherInfo{
			.temperature = int(std::lround(temperature)),
			.high = int(std::lround(
				first(u"temperature_2m_max"_q, temperature))),
			.low = int(std::lround(
				first(u"temperature_2m_min"_q, temperature))),
			.wind = int(std::lround(
				current.value(u"wind_speed_10m"_q).toDouble())),
			.code = current.value(u"weather_code"_q).toInt(),
		});
	});
}

void ShowWeatherToast(not_null<SessionController*> controller) {
	const auto place = SavedPlace();
	if (!place) {
		return;
	}
	const auto weak = base::make_weak(controller);
	const auto name = place->name;
	FetchWeather(*place, [=](std::optional<WeatherInfo> info) {
		const auto strong = weak.get();
		if (!strong || !info) {
			return;
		}
		const auto [emoji, text] = DescribeCode(info->code);
		const auto first = strong->session().user()->firstName;
		auto body = emoji + u" "_q + name + u": "_q
			+ Degrees(info->temperature)
			+ (text.isEmpty() ? QString() : (u", "_q + text))
			+ u"\nДнём до "_q + Degrees(info->high)
			+ u", ночью до "_q + Degrees(info->low)
			+ u", ветер "_q + QString::number(info->wind) + u" м/с\n"_q
			+ Wish(*info)
			+ u" Хорошего дня!"_q;
		strong->showToast(Ui::Toast::Config{
			.title = Greeting()
				+ (first.isEmpty() ? QString() : (u", "_q + first))
				+ u"!"_q,
			.text = { std::move(body) },
			.duration = crl::time(9000),
		});
	});
}

void StartWeather(not_null<SessionController*> controller) {
	if (!PluginEnabled(u"weather"_q)) {
		return;
	}
	const auto weak = base::make_weak(controller);
	base::call_delayed(crl::time(2500), controller, [=] {
		const auto strong = weak.get();
		if (!strong) {
			return;
		} else if (SavedPlace()) {
			ShowWeatherToast(strong);
		} else if (!Data::LiquidStore::Value(
				QString::fromLatin1(kWeatherHintKey)).toBool()) {
			Data::LiquidStore::SetValue(
				QString::fromLatin1(kWeatherHintKey),
				true);
			strong->showToast(
				u"🌤 Хочешь погоду при запуске? Ctrl+Shift+K → «Погода» "
				"и впиши свой город"_q,
				crl::time(6000));
		}
	});
}

} // namespace

void StartFun(not_null<SessionController*> controller) {
	const auto window = controller->widget();
	if (!window->property(kDrawingProperty).toBool()) {
		window->setProperty(kDrawingProperty, true);
		const auto shortcut = new QShortcut(
			QKeySequence(u"Ctrl+Shift+D"_q),
			window.get(),
			nullptr,
			nullptr,
			Qt::WindowShortcut);
		const auto weak = base::make_weak(controller);
		QObject::connect(shortcut, &QShortcut::activated, [=] {
			if (const auto strong = weak.get()) {
				ToggleDrawing(strong);
			}
		});
	}
	static auto started = false;
	if (!started) {
		started = true;
		StartWeather(controller);
	}
}

void ToggleDrawing(not_null<SessionController*> controller) {
	if (!PluginEnabled(u"draw"_q)) {
		controller->showToast(u"Рисовалка выключена в «Плагинах»"_q);
		return;
	}
	const auto overlay = EnsureOverlay(controller->widget().get());
	overlay->setDrawing(!overlay->drawing());
}

void ClearDrawing(not_null<SessionController*> controller) {
	if (const auto overlay = FindOverlay(controller->widget().get())) {
		overlay->clear();
	}
}

void CastManta(not_null<SessionController*> controller) {
	const auto window = controller->widget();
	if (const auto active = MantaCast::Find(window.get())) {
		// Like the item in the game: pressed again while it is active.
		const auto seconds = (active->remaining() + 999) / 1000;
		controller->showToast(u"⏳ Предмет перезаряжается ("_q
			+ QString::number(seconds)
			+ u" с)"_q);
		return;
	} else if (window->isMinimized() || !window->isVisible()) {
		return;
	}
	new MantaCast(window.get());
}

not_null<Ui::RpWidget*> CreateMantaButton(
		not_null<Ui::RpWidget*> parent,
		Fn<void()> clicked) {
	const auto result = Ui::CreateChild<MantaButton>(parent.get());
	result->setClickedCallback(std::move(clicked));
	return result;
}

void ShowWeatherBox(not_null<SessionController*> controller) {
	const auto place = SavedPlace();
	const auto weak = base::make_weak(controller);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"🌤 Погода"_q));
		const auto field = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			rpl::single(u"Твой город"_q),
			place ? place->name : QString()));
		const auto status = box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			u"При запуске aglergram покажет погоду и пожелает хорошего "
				"дня. Данные — open-meteo.com, город хранится только на "
				"этом компьютере."_q,
			st::boxDividerLabel));
		box->setFocusCallback([=] {
			field->setFocusFast();
			field->selectAll();
		});
		const auto searching = std::make_shared<bool>(false);
		const auto save = [=] {
			const auto city = field->getLastText().trimmed();
			if (city.isEmpty() || *searching) {
				return;
			}
			*searching = true;
			status->setText(u"Ищу город…"_q);
			const auto guard = QPointer<Ui::GenericBox>(box.get());
			FindPlace(city, [=](std::optional<WeatherPlace> found) {
				*searching = false;
				if (!found) {
					if (guard) {
						status->setText(
							u"Не нашёл такой город, попробуй иначе"_q);
					}
					return;
				}
				SavePlace(*found);
				if (guard) {
					guard->closeBox();
				}
				if (const auto strong = weak.get()) {
					ShowWeatherToast(strong);
				}
			});
		};
		field->submits() | rpl::on_next(save, field->lifetime());
		box->addButton(rpl::single(u"Сохранить"_q), save);
		if (place) {
			box->addLeftButton(rpl::single(u"Убрать"_q), [=] {
				Data::LiquidStore::SetValue(
					QString::fromLatin1(kWeatherKey),
					QJsonValue());
				box->closeBox();
			});
		}
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

} // namespace Window::Liquid
