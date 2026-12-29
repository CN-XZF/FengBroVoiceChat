// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "FengWindow.h"
#include "FengStyle.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QShortcut>
#include <QScreen>
#include <QWindow>

namespace {

#ifdef Q_OS_WIN
// One shared filter, attached only to top-level client windows.
class CornerFilter final : public QObject {
public:
	using QObject::QObject;

	static void apply(QWidget *window) {
		if (!window->isWindow() || window->graphicsProxyWidget() || window->isMaximized() || window->isFullScreen()) {
			window->clearMask();
			return;
		}
		if (window->isMinimized() || window->size().isEmpty())
			return;

		// Native frames must be composed by Windows. A client mask can clip the caption at high DPI.
		if (!window->windowFlags().testFlag(Qt::FramelessWindowHint)) {
			if (!window->mask().isEmpty())
				window->clearMask();
			return;
		}
		const QRect bounds = window->rect();
		constexpr int radius = 10;
		QPainterPath outline;
		outline.addRoundedRect(QRectF(bounds), radius, radius);
		window->setMask(QRegion(outline.toFillPolygon().toPolygon()));
	}

protected:
	bool eventFilter(QObject *object, QEvent *event) override {
		switch (event->type()) {
			case QEvent::Show:
			case QEvent::Resize:
			case QEvent::WindowStateChange:
			case QEvent::ParentChange:
				apply(static_cast< QWidget * >(object));
				break;
			default:
				break;
		}
		return false;
	}
};

void toggleMaximize(QWidget *window) {
	if (window->isMaximized())
		window->showNormal();
	else
		window->showMaximized();
}

class CaptionButton final : public QAbstractButton {
public:
	enum Kind { Minimize, Maximize, Close };
	CaptionButton(Kind kind, QWidget *parent) : QAbstractButton(parent), m_kind(kind) {
		setFixedSize(43, 38);
		setFocusPolicy(Qt::NoFocus);
		setObjectName(kind == Close
						  ? QStringLiteral("captionClose")
						  : kind == Maximize ? QStringLiteral("captionMaximize") : QStringLiteral("captionMinimize"));
		sync();
		connect(this, &QAbstractButton::clicked, this, [this]() {
			if (m_kind == Close)
				window()->close();
			else if (m_kind == Minimize)
				window()->showMinimized();
			else
				toggleMaximize(window());
		});
	}

	void sync() {
		const QString label =
			m_kind == Close ? tr("关闭")
							: m_kind == Minimize ? tr("最小化") : window()->isMaximized() ? tr("还原") : tr("最大化");
		setAccessibleName(label);
		setToolTip(label);
		update();
	}

protected:
	void enterEvent(QEnterEvent *event) override {
		QAbstractButton::enterEvent(event);
		update();
	}
	void leaveEvent(QEvent *event) override {
		QAbstractButton::leaveEvent(event);
		update();
	}
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const bool hover = underMouse() || isDown();
		const QColor ink = palette().color(QPalette::ButtonText);
		if (hover) {
			QColor fill = m_kind == Close ? QColor(211, 61, 80) : ink;
			if (m_kind != Close)
				fill.setAlpha(isDown() ? 48 : 26);
			p.setPen(Qt::NoPen);
			p.setBrush(fill);
			p.drawRoundedRect(rect().adjusted(2, 4, -2, -4), 6, 6);
		}
		p.setPen(QPen(hover && m_kind == Close ? QColor(Qt::white) : ink, 1.35));
		p.setBrush(Qt::NoBrush);
		p.translate(width() / 2.0, height() / 2.0);
		if (m_kind == Minimize) {
			p.drawLine(QPointF(-5, 0.5), QPointF(5, 0.5));
		} else if (m_kind == Close) {
			p.drawLine(-5, -5, 5, 5);
			p.drawLine(-5, 5, 5, -5);
		} else if (window()->isMaximized()) {
			p.drawRoundedRect(QRectF(-5, -3, 8, 8), 1, 1);
			p.drawPolyline(
				QPolygonF({ QPointF(-3, -4), QPointF(-3, -5), QPointF(5, -5), QPointF(5, 3), QPointF(4, 3) }));
		} else {
			p.drawRoundedRect(QRectF(-5, -5, 10, 10), 1.5, 1.5);
		}
	}

private:
	Kind m_kind;
};

// Only the thin edge mask receives pointer events. Interior controls and menus
// retain their normal input handling, including keyboard accelerators.
class WindowFrame final : public QWidget {
public:
	WindowFrame(QWidget *host, QWidget *bar, QMenuBar *menu = nullptr) : QWidget(host), m_bar(bar), m_menu(menu) {
		setObjectName(QStringLiteral("fengResizeEdges"));
		setAttribute(Qt::WA_NoSystemBackground);
		setMouseTracking(true);
		FengWindow::watchCorners(host);
		host->installEventFilter(this);
		bar->installEventFilter(this);

		auto *buttons = new QWidget(bar);
		auto *row     = new QHBoxLayout(buttons);
		row->setContentsMargins(0, 0, 5, 0);
		row->setSpacing(0);
		if (menu) {
			row->addWidget(new CaptionButton(CaptionButton::Minimize, buttons));
			m_maximize = new CaptionButton(CaptionButton::Maximize, buttons);
			row->addWidget(m_maximize);
		}
		row->addWidget(new CaptionButton(CaptionButton::Close, buttons));
		if (menu)
			menu->setCornerWidget(buttons, Qt::TopRightCorner);
		else
			bar->layout()->addWidget(buttons);
		auto *shortcut = new QShortcut(QKeySequence(Qt::ALT | Qt::Key_Space), host);
		connect(shortcut, &QShortcut::activated, this, [this]() {
			if (m_bar->isVisible())
				systemMenu(m_bar->mapToGlobal(QPoint(0, m_bar->height())));
		});
	}

protected:
	bool eventFilter(QObject *obj, QEvent *event) override {
		if (obj == parentWidget()) {
			if (event->type() == QEvent::Resize || event->type() == QEvent::Show
				|| event->type() == QEvent::WindowStateChange) {
				QWidget *host       = parentWidget();
				const bool floating = host->windowFlags().testFlag(Qt::FramelessWindowHint) && !host->isMaximized()
									  && !host->isFullScreen();
				const bool active = floating && host->minimumSize() != host->maximumSize();
				if (active) {
					setGeometry(host->rect());
					setMask(QRegion(rect()) - QRegion(rect().adjusted(5, 5, -5, -5)));
					raise();
				}
				setVisible(active);
				if (m_maximize && event->type() == QEvent::WindowStateChange)
					m_maximize->sync();
			}
			return false;
		}
		if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonDblClick)
			return false;
		auto *mouse = static_cast< QMouseEvent * >(event);
		if (m_menu && m_menu->actionAt(mouse->position().toPoint()))
			return false;
		if (mouse->button() == Qt::RightButton) {
			systemMenu(mouse->globalPosition().toPoint());
			return true;
		}
		if (mouse->button() != Qt::LeftButton)
			return false;
		if (event->type() == QEvent::MouseButtonDblClick) {
			if (m_maximize)
				toggleMaximize(window());
			return true;
		}
		return window()->windowHandle() && window()->windowHandle()->startSystemMove();
	}
	void mouseMoveEvent(QMouseEvent *event) override {
		const auto edges = edgesAt(event->position().toPoint());
		const bool left = edges.testFlag(Qt::LeftEdge), top = edges.testFlag(Qt::TopEdge);
		const bool x = left || edges.testFlag(Qt::RightEdge), y = top || edges.testFlag(Qt::BottomEdge);
		setCursor(x && y ? (left == top ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor)
						 : x ? Qt::SizeHorCursor : y ? Qt::SizeVerCursor : Qt::ArrowCursor);
	}
	void mousePressEvent(QMouseEvent *event) override {
		const auto edges = edgesAt(event->position().toPoint());
		if (edges && event->button() == Qt::LeftButton && window()->windowHandle())
			window()->windowHandle()->startSystemResize(edges);
	}

private:
	QWidget *m_bar;
	QMenuBar *m_menu;
	CaptionButton *m_maximize = nullptr;
	Qt::Edges edgesAt(QPoint point) const {
		Qt::Edges result;
		if (window()->minimumWidth() != window()->maximumWidth()) {
			if (point.x() < 10)
				result |= Qt::LeftEdge;
			else if (point.x() >= width() - 10)
				result |= Qt::RightEdge;
		}
		if (window()->minimumHeight() != window()->maximumHeight()) {
			if (point.y() < 10)
				result |= Qt::TopEdge;
			else if (point.y() >= height() - 10)
				result |= Qt::BottomEdge;
		}
		return result;
	}
	void systemMenu(QPoint pos) {
		auto *menu = new QMenu(window());
		menu->setAttribute(Qt::WA_DeleteOnClose);
		if (m_maximize) {
			menu->addAction(tr("最小化"), window(), &QWidget::showMinimized);
			menu->addAction(m_maximize->toolTip(), m_maximize, &QAbstractButton::click);
			menu->addSeparator();
		}
		menu->addAction(tr("关闭"), window(), &QWidget::close);
		menu->popup(pos);
	}
};

class TitleLabel final : public QLabel {
public:
	explicit TitleLabel(QWidget *host) : QLabel(host) {
		setTextFormat(Qt::PlainText);
		setObjectName(QStringLiteral("fengCaptionText"));
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		connect(host, &QWidget::windowTitleChanged, this, [this]() { sync(); });
		sync();
	}

protected:
	void resizeEvent(QResizeEvent *e) override {
		QLabel::resizeEvent(e);
		sync();
	}

private:
	void sync() {
		const auto title = window()->windowTitle();
		setText(fontMetrics().elidedText(title, Qt::ElideRight, width()));
	}
};
#endif
} // namespace

void FengWindow::watchCorners(QWidget *window) {
#ifdef Q_OS_WIN
	if (!window || !window->isWindow() || window->graphicsProxyWidget())
		return;
	switch (window->windowType()) {
		case Qt::Window:
		case Qt::Dialog:
		case Qt::Sheet:
		case Qt::Tool:
		case Qt::SplashScreen:
			break;
		case Qt::Popup:
			if (!qobject_cast< QMenu * >(window))
				return;
			break;
		default:
			return;
	}
	if (!window->windowFlags().testFlag(Qt::FramelessWindowHint))
		return;
	static auto *filter = new CornerFilter(qApp);
	window->installEventFilter(filter);
	if (window->isVisible())
		CornerFilter::apply(window);
#else
	Q_UNUSED(window);
#endif
}

void FengWindow::installMainBar(QMainWindow *window) {
#ifdef Q_OS_WIN
	auto *bar = window->menuBar();
	bar->setNativeMenuBar(false);
	bar->setMinimumHeight(42);
	auto *logo = new QLabel(bar);
	logo->setAlignment(Qt::AlignCenter);
	logo->setFixedSize(49, 40);
	logo->setPixmap(window->windowIcon().pixmap(QSize(23, 23)));
	logo->setAttribute(Qt::WA_TransparentForMouseEvents);
	bar->setCornerWidget(logo, Qt::TopLeftCorner);
	new WindowFrame(window, bar, bar);
#else
	Q_UNUSED(window);
#endif
}

void FengWindow::decorate(QWidget *window, bool keepStyle) {
	auto *layout = window->layout();
	if (!layout || !window->isWindow() || window->graphicsProxyWidget() || layout->menuBar())
		return;
	QString base = window->property("fengLight").toString();
	QString dark = window->property("fengDark").toString();
	if (!keepStyle) {
		layout->setContentsMargins(20, 16, 20, 18);
		layout->setSpacing(12);
		window->setProperty("fengPopup", true);
		for (auto *box : window->findChildren< QDialogButtonBox * >()) {
			for (auto *button : box->buttons()) {
				if (box->buttonRole(button) == QDialogButtonBox::AcceptRole)
					button->setProperty("primary", true);
			}
		}
		base += QStringLiteral(R"FENG(
QWidget[fengPopup="true"] { background: #f7f9fc; color: #1e3049; border: 1px solid #d9e1ef; }
QLabel, QCheckBox, QRadioButton { color: #344962; background: transparent; }
QLabel#popupHeading { color: #192d48; font-size: 18px; font-weight: 600; }
QLabel#popupNote { color: #5a6e89; }
QLabel#registrationDetails { background: #e9eff9; color: #1c539a; border-radius: 8px; padding: 12px; }
QCheckBox, QRadioButton { spacing: 7px; min-height: 22px; }
QGroupBox { background: #ffffff; color: #213955; border: 1px solid #dae3ef; border-radius: 9px; margin-top: 9px; padding-top: 15px; }
QGroupBox::title { subcontrol-origin: margin; left: 11px; padding: 0 5px; }
QLineEdit, QComboBox, QAbstractSpinBox, QTextEdit, QPlainTextEdit, QTreeView, QListWidget, QTableView {
 background: #ffffff; color: #223752; border: 1px solid #d5dfec; border-radius: 7px; padding: 5px 8px;
 selection-background-color: #3277dc; selection-color: white; alternate-background-color: #f0f4fa;
}
QLineEdit, QComboBox, QAbstractSpinBox { min-height: 21px; }
QComboBox QLineEdit, QAbstractSpinBox QLineEdit { border: none; padding: 0; min-height: 0; }
QLineEdit:focus, QComboBox:focus, QTextEdit:focus, QPlainTextEdit:focus { border-color: #478cec; }
QTreeView::item, QListWidget::item { min-height: 24px; }
QHeaderView, QHeaderView::section { background: #e9eff7; color: #304560; border: none; padding: 4px; }
QPushButton { color: #274064; background: white; border: 1px solid #d5dfed; border-radius: 7px; padding: 6px 13px; }
QPushButton:hover { background: #e5edfc; }
QPushButton:focus { border-color: #4a8bea; }
QPushButton[primary="true"] { background: #286add; color: white; border-color: #286add; }
QPushButton[primary="true"]:hover { background: #195bc7; }
QPushButton[destructive="true"] { background: #ca4252; border-color: #ca4252; color: white; }
QPushButton[destructive="true"]:hover { background: #b63042; }
QLabel:disabled, QCheckBox:disabled, QRadioButton:disabled, QPushButton:disabled, QLineEdit:disabled { color: #8191a6; }
QTabWidget::pane { border: 1px solid #dce4ee; border-radius: 8px; }
QTabBar::tab { padding: 7px 12px; border-bottom: 2px solid transparent; color: #526780; background: transparent; }
QTabBar::tab:selected { color: #225fc1; border-bottom-color: #387bed; }
)FENG");
		dark += QStringLiteral(R"FENG(
QWidget[fengPopup="true"] { color: #e3eaf6; background: #191c22; border-color: #343944; }
QLabel, QCheckBox, QRadioButton { color: #d6deeb; }
QLabel#popupHeading { color: #f2f5fb; }
QLabel#popupNote { color: #a9b7cd; }
QLabel#registrationDetails { background: #242e40; color: #a6cbff; }
QGroupBox { background: #1e222a; border-color: #343b47; color: #e3ebf8; }
QLineEdit, QComboBox, QAbstractSpinBox, QTextEdit, QPlainTextEdit, QTreeView, QListWidget, QTableView {
 background: #13161b; color: #e5ebf5; border-color: #393f4d; alternate-background-color: #20252d;
}
QHeaderView, QHeaderView::section { background: #282e39; color: #dae4f3; }
QPushButton { color: #dbe4f2; background: #282e38; border-color: #404857; }
QPushButton:hover { background: #343e4d; }
QLabel:disabled, QCheckBox:disabled, QRadioButton:disabled, QPushButton:disabled, QLineEdit:disabled { color: #8793a7; }
QTabWidget::pane { border-color: #353d4a; }
QTabBar::tab { color: #a9b6cc; }
QTabBar::tab:selected { color: #94c0ff; border-bottom-color: #72aaff; }
)FENG");
	}
#ifdef Q_OS_WIN
	window->setWindowFlag(Qt::FramelessWindowHint);
	auto *bar = new QFrame(window);
	bar->setObjectName(QStringLiteral("fengCaption"));
	auto *row = new QHBoxLayout(bar);
	row->setContentsMargins(15, 0, 0, 0);
	row->setSpacing(9);
	auto *icon = new QLabel(bar);
	icon->setPixmap(window->windowIcon().pixmap(QSize(19, 19)));
	icon->setAttribute(Qt::WA_TransparentForMouseEvents);
	row->addWidget(icon);
	row->addWidget(new TitleLabel(window), 1);
	layout->setMenuBar(bar);
	new WindowFrame(window, bar);
	base += QStringLiteral(R"FENG(
QAbstractButton#captionClose { color: #344962; }
QFrame#fengCaption { background: #edf2f9; border: none; border-bottom: 1px solid #dce4f0; color: #435571; }
QLabel#fengCaptionText { font-size: 14px; font-weight: 600; color: #263e5b; background: transparent; }
)FENG");
	dark += QStringLiteral(R"FENG(
QAbstractButton#captionClose { color: #e6ebf5; }
QFrame#fengCaption { background: #15181e; border-color: #303642; color: #c9d3e4; }
QLabel#fengCaptionText { color: #e6ebf5; }
)FENG");
#endif
	FengStyle::bind(window, base, dark);
}

namespace {
QLabel *addText(QVBoxLayout *column, const QString &text, const QString &name) {
	auto *label = new QLabel();
	label->setTextFormat(Qt::PlainText);
	label->setText(text);
	label->setObjectName(name);
	label->setWordWrap(true);
	column->addWidget(label);
	return label;
}
} // namespace

bool FengWindow::askMicrophone(bool (*openSettings)()) {
	QDialog dialog;
	dialog.setWindowTitle(QStringLiteral("Feng Bro Voice Chat"));
	auto *column = new QVBoxLayout(&dialog);
	addText(column, QStringLiteral("允许使用麦克风吗？"), QStringLiteral("popupHeading"));
	addText(column, QStringLiteral("启用后，麦克风将用于语音通话和输入电平检测。\n"
								  "选择“仅收听”不会启动麦克风。"), QStringLiteral("popupBody"));
	auto *note = addText(column, QStringLiteral("你可以随时在“设置 → 音频输入”中更改选择。"), QStringLiteral("popupNote"));
	auto *privacy = new QPushButton(QStringLiteral("打开 Windows 麦克风设置"), &dialog);
	privacy->setAutoDefault(false);
	privacy->setToolTip(QStringLiteral("如果系统阻止访问，请允许桌面应用使用麦克风。"));
	column->addWidget(privacy, 0, Qt::AlignLeft);
	column->addSpacing(4);
	auto *actions = new QHBoxLayout();
	auto *listen = new QPushButton(QStringLiteral("仅收听"), &dialog);
	auto *enable = new QPushButton(QStringLiteral("启用麦克风"), &dialog);
	enable->setProperty("primary", true);
	enable->setAutoDefault(false);
	listen->setDefault(true);
	actions->addStretch();
	actions->addWidget(listen);
	actions->addWidget(enable);
	column->addLayout(actions);
	QObject::connect(enable, &QPushButton::clicked, &dialog, &QDialog::accept);
	QObject::connect(listen, &QPushButton::clicked, &dialog, &QDialog::reject);
	QObject::connect(privacy, &QPushButton::clicked, &dialog, [&]() {
		if (!openSettings()) {
			note->setText(QStringLiteral("请打开 Windows 设置 → 隐私和安全性 → 麦克风，允许桌面应用访问麦克风。"));
			dialog.adjustSize();
		}
	});
	decorate(&dialog);
	dialog.ensurePolished();
	const int width = qMax(440, dialog.fontMetrics().height() * 24);
	dialog.setFixedWidth(qMin(width, dialog.screen()->availableGeometry().width() - 24));
	dialog.adjustSize();
	listen->setFocus();
	return dialog.exec() == QDialog::Accepted;
}

FengWindow::ExitChoice FengWindow::confirmExit(QWidget *parent, bool &remember) {
	QDialog dialog(parent);
	dialog.setObjectName(QStringLiteral("exitPrompt"));
	dialog.setWindowTitle(QObject::tr("关闭窗口"));
	auto *column = new QVBoxLayout(&dialog);
	addText(column, QObject::tr("要退出 Feng Bro 吗？"), QStringLiteral("popupHeading"));
	addText(column, QObject::tr("最小化后仍可保持语音连接。退出将断开连接。"), QStringLiteral("popupNote"));
	auto *check = new QCheckBox(QObject::tr("记住本次选择"), &dialog);
	column->addWidget(check);
	column->addSpacing(6);
	auto *row  = new QHBoxLayout();
	auto *quit = new QPushButton(QObject::tr("退出"), &dialog);
	quit->setProperty("destructive", true);
	auto *cancel   = new QPushButton(QObject::tr("取消"), &dialog);
	auto *minimize = new QPushButton(QObject::tr("最小化"), &dialog);
	minimize->setProperty("primary", true);
	minimize->setDefault(true);
	row->addWidget(quit);
	row->addStretch();
	row->addWidget(cancel);
	row->addWidget(minimize);
	column->addLayout(row);
	QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
	QObject::connect(quit, &QPushButton::clicked, &dialog, &QDialog::accept);
	QObject::connect(minimize, &QPushButton::clicked, &dialog, [&dialog]() { dialog.done(2); });
	decorate(&dialog);
	dialog.setFixedWidth(412);
	dialog.adjustSize();
	dialog.setFixedHeight(dialog.height());
	const int result = dialog.exec();
	remember         = check->isChecked();
	return result == 2 ? ExitChoice::Minimize : result == QDialog::Accepted ? ExitChoice::Quit : ExitChoice::Cancel;
}

bool FengWindow::confirmRegistration(QWidget *parent, const QString &username, const QString &server) {
	QDialog dialog(parent);
	dialog.setObjectName(QStringLiteral("registrationPrompt"));
	dialog.setWindowTitle(QObject::tr("注册服务器账号"));
	auto *column = new QVBoxLayout(&dialog);
	addText(column, QObject::tr("确认注册这个名字？"), QStringLiteral("popupHeading"));
	auto *details = addText(column, QObject::tr("用户名    %1\n服务器    %2").arg(username, server),
							QStringLiteral("registrationDetails"));
	details->setTextInteractionFlags(Qt::TextSelectableByMouse);
	addText(column, QObject::tr("注册后，用户名将与当前客户端证书绑定。你无法自行改名或撤销注册，换设备前请备份证书。"),
			QStringLiteral("popupNote"));
	column->addSpacing(6);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("确认注册"));
	buttons->button(QDialogButtonBox::Cancel)->setText(QObject::tr("取消"));
	buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
	buttons->button(QDialogButtonBox::Cancel)->setFocus();
	column->addWidget(buttons);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	decorate(&dialog);
	dialog.setFixedWidth(424);
	dialog.adjustSize();
	return dialog.exec() == QDialog::Accepted;
}
