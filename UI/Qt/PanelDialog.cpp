#include <UI/Qt/BookmarkDialog.h>
#include <UI/Qt/CardDialog.h>
#include <UI/Qt/ChromeStyle.h>
#include <UI/Qt/NativeTextEditingLineEdit.h>
#include <UI/Qt/PanelDialog.h>
#include <UI/Qt/PanelIcons.h>
#include <UI/Qt/TabPanels.h>
#include <UI/Qt/Theme.h>

#include <QAbstractButton>
#include <QAbstractListModel>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace Ladybird {

static constexpr int COLOR_BUTTON_SIZE = 28;
static constexpr int ICON_COLUMNS = 10;
static constexpr int ICON_ROWS = 6;
static constexpr int SCROLL_BAR_WIDTH = 8;
static constexpr int ICON_GRID_WIDTH = CardDialog::CARD_WIDTH - (2 * CardDialog::CARD_PADDING);
// NB: The list wraps its last column if the tiles fill all of its width.
static constexpr int ICON_TILE_SIZE = (ICON_GRID_WIDTH - SCROLL_BAR_WIDTH - 2) / ICON_COLUMNS;
static constexpr int ICON_ROLE = Qt::UserRole + 1;
// Long enough for an emoji made of several code points.
static constexpr int MAX_TEXT_ICON_LENGTH = 8;

class PanelIconModel final : public QAbstractListModel {
public:
    PanelIconModel(QString const& current_icon, QObject* parent)
        : QAbstractListModel(parent)
        , m_current_icon(current_icon)
    {
        search({});
    }

    void search(QString const& query)
    {
        beginResetModel();
        m_icons.clear();
        if (query.isEmpty()) {
            m_icons.append(QString {});
            if (!m_current_icon.isEmpty() && !m_current_icon.startsWith(LUCIDE_PREFIX))
                m_icons.append(m_current_icon);
            for (auto const& icon : m_set->icons())
                m_icons.append(LUCIDE_PREFIX + icon.name);
        } else {
            // An emoji or one or two letters can be the icon themselves.
            if (query.size() <= 2 || (query.size() <= MAX_TEXT_ICON_LENGTH && !query[0].isLetterOrNumber()))
                m_icons.append(query);
            for (auto const& name : m_set->search(query))
                m_icons.append(LUCIDE_PREFIX + name);
        }
        endResetModel();
    }

    QModelIndex index_of(QString const& icon) const { return index(static_cast<int>(m_icons.indexOf(icon))); }

    virtual int rowCount(QModelIndex const& parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(m_icons.size()); }

    virtual QVariant data(QModelIndex const& index, int role) const override
    {
        if (!index.isValid())
            return {};
        auto const& icon = m_icons[index.row()];
        if (role == ICON_ROLE)
            return icon;
        if (role != Qt::ToolTipRole && role != Qt::AccessibleTextRole)
            return {};
        if (icon.isEmpty())
            return QStringLiteral("First letter of the name");
        return icon.startsWith(LUCIDE_PREFIX) ? icon.sliced(LUCIDE_PREFIX.size()).replace('-', ' ') : icon;
    }

private:
    std::shared_ptr<LucideIcons const> m_set { LucideIcons::load() };
    QString m_current_icon;
    QStringList m_icons;
};

class PanelIconDelegate final : public QStyledItemDelegate {
public:
    PanelIconDelegate(QLineEdit const& name, QColor const& color, QObject* parent)
        : QStyledItemDelegate(parent)
        , m_name(name)
        , m_color(color)
    {
    }

    virtual QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const override { return { ICON_TILE_SIZE, ICON_TILE_SIZE }; }

    virtual void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        auto text = Theme::panel().text;
        auto is_selected = option.state.testFlag(QStyle::State_Selected);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (is_selected || option.state.testFlag(QStyle::State_MouseOver)) {
            auto fill = is_selected ? Theme::accent() : text;
            fill.setAlphaF(is_selected ? 0.25 : 0.08);
            painter->setBrush(fill);
            painter->setPen(is_selected ? QPen(Theme::accent(), option.state.testFlag(QStyle::State_HasFocus) ? 2 : 1) : Qt::NoPen);
            painter->drawRoundedRect(QRectF(option.rect).adjusted(2, 2, -2, -2), 6, 6);
        }
        paint_panel_icon(*painter, option.rect, index.data(ICON_ROLE).toString(), m_name.text().trimmed(), m_color.isValid() ? m_color : text);
        painter->restore();
    }

private:
    QLineEdit const& m_name;
    // Changes as another color is chosen.
    QColor const& m_color;
};

// A color to choose among those beside it, shown as a disc. An invalid color shows as a crossed out circle.
class ColorButton final : public QAbstractButton {
public:
    ColorButton(QColor const& color, QString const& name, QWidget* parent)
        : QAbstractButton(parent)
        , m_color(color)
    {
        setCheckable(true);
        setAutoExclusive(true);
        setFixedSize(COLOR_BUTTON_SIZE, COLOR_BUTTON_SIZE);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        setToolTip(name);
        setAccessibleName(name);
    }

private:
    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto center = QRectF(rect()).center();
        auto text = Theme::panel().text;
        if (isChecked() || hasFocus()) {
            painter.setPen(QPen(Theme::accent(), hasFocus() ? 2.5 : 1.5));
            painter.drawEllipse(center, 12, 12);
        } else if (underMouse()) {
            text.setAlphaF(0.12);
            painter.setPen(Qt::NoPen);
            painter.setBrush(text);
            painter.drawEllipse(center, 12, 12);
        }
        if (m_color.isValid()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(m_color);
            painter.drawEllipse(center, 8, 8);
            return;
        }
        painter.setPen(QPen(Theme::panel().muted, 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(center, 7.25, 7.25);
        painter.drawLine(center + QPointF(-5, 5), center + QPointF(5, -5));
    }

    QColor m_color;
};

static QString icon_grid_style_sheet()
{
    auto const& panel = Theme::panel();
    return QStringLiteral(R"(
QListView { background: transparent; border: 0; }
QListView QScrollBar:vertical { background: %4; width: %1px; }
QListView QScrollBar::handle:vertical { background: %2; border-radius: %3px; min-height: 20px; }
QListView QScrollBar::add-line:vertical, QListView QScrollBar::sub-line:vertical { height: 0; }
QListView QScrollBar::add-page:vertical, QListView QScrollBar::sub-page:vertical { background: %4; }
)")
        .arg(SCROLL_BAR_WIDTH)
        .arg(panel.muted.name())
        .arg(SCROLL_BAR_WIDTH / 2)
        .arg(panel.surface.name());
}

class NameDialog : public CardDialog {
public:
    NameDialog(QWidget* parent, QString const& title, QString const& name)
        : CardDialog(parent, title, title)
        , m_name(new NativeTextEditingLineEdit(&card()))
    {
        m_name->setText(name);
        m_name->selectAll();
        add_field("Name", m_name);
    }

    QString name() const { return m_name->text().trimmed(); }

    // NB: Called last, as the Tab key goes through widgets in the order that they are created in.
    void add_buttons(QString const& accept_text)
    {
        add_dismiss_button("Cancel");
        auto& accept_button = add_accept_button(accept_text, IsPrimary::Yes);
        accept_button.setDefault(true);
        accept_button.setEnabled(!name().isEmpty());
        connect(m_name, &QLineEdit::textChanged, &accept_button, [this, &accept_button] {
            accept_button.setEnabled(!name().isEmpty());
        });
        m_name->setFocus();
    }

protected:
    void add_field(QString const& label, QWidget* field)
    {
        content_layout().addWidget(create_bookmark_field_row(&card(), label, field));
    }

    virtual QString content_style_sheet() const override { return ChromeStyle::bookmark_fields_style_sheet(palette()); }

    QLineEdit* m_name { nullptr };
};

class PanelDialog final : public NameDialog {
public:
    PanelDialog(QWidget* parent, QString const& title, QString const& accept_text, TabOutline::Panel const& panel, PanelDialogFocus focus)
        : NameDialog(parent, title, panel.name)
        , m_icon(panel.icon)
        , m_color(panel.color)
    {
        auto* colors = new QWidget(&card());
        auto* color_layout = new QHBoxLayout(colors);
        color_layout->setContentsMargins(0, 0, 0, 0);
        color_layout->setSpacing(4);
        auto is_in_palette = !outline_color_name(panel.color).isEmpty();
        auto add_color = [&](QColor const& color, QString const& name) {
            auto* button = new ColorButton(color, name, colors);
            button->setChecked(color == panel.color);
            // NB: The Tab key goes to the chosen color. Qt only sees to that once one of them has had the focus.
            if (!button->isChecked() && (color.isValid() || is_in_palette))
                button->setFocusPolicy(Qt::ClickFocus);
            color_layout->addWidget(button);
            connect(button, &QAbstractButton::toggled, this, [this, color](bool checked) {
                if (!checked)
                    return;
                m_color = color;
                m_grid->viewport()->update();
            });
        };
        add_color({}, "None");
        for (auto const& [name, color] : OUTLINE_COLORS)
            add_color(QColor::fromRgb(color), name);
        color_layout->addStretch(1);
        add_field("Color", colors);

        m_search = new NativeTextEditingLineEdit(&card());
        m_search->setPlaceholderText("Search icons");
        m_search->installEventFilter(this);
        add_field("Icon", m_search);

        m_model = new PanelIconModel(panel.icon, this);
        m_grid = new QListView(&card());
        m_grid->setAccessibleName("Icons");
        m_grid->setFlow(QListView::LeftToRight);
        m_grid->setWrapping(true);
        m_grid->setResizeMode(QListView::Adjust);
        m_grid->setUniformItemSizes(true);
        m_grid->setMouseTracking(true);
        m_grid->setFrameShape(QFrame::NoFrame);
        m_grid->viewport()->setAutoFillBackground(false);
        m_grid->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_grid->setItemDelegate(new PanelIconDelegate(*m_name, m_color, m_grid));
        m_grid->setModel(m_model);
        m_grid->setFixedSize(ICON_GRID_WIDTH, ICON_ROWS * ICON_TILE_SIZE);
        content_layout().addWidget(m_grid);
        m_no_match = new QLabel("No icons found", m_grid);
        m_no_match->setAlignment(Qt::AlignCenter);
        m_no_match->setGeometry(m_grid->rect());

        connect(m_grid, &QListView::doubleClicked, this, [this] {
            if (!name().isEmpty())
                accept();
        });
        connect(m_name, &QLineEdit::textChanged, m_grid->viewport(), qOverload<>(&QWidget::update));
        connect(m_search, &QLineEdit::textChanged, this, [this] {
            m_model->search(m_search->text().trimmed());
            select_icon();
        });
        select_icon();
        add_buttons(accept_text);
        if (focus == PanelDialogFocus::Icon)
            m_search->setFocus();
    }

    PanelLook look() const
    {
        auto chosen = m_grid->currentIndex();
        return { name(), chosen.isValid() ? chosen.data(ICON_ROLE).toString() : m_icon, m_color };
    }

private:
    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == m_search && event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Down) {
            m_grid->setFocus(Qt::OtherFocusReason);
            return true;
        }
        return NameDialog::eventFilter(watched, event);
    }

    virtual QString content_style_sheet() const override { return NameDialog::content_style_sheet() + icon_grid_style_sheet(); }

    // Selects the icon that the panel has, or the best match of a search.
    void select_icon()
    {
        auto index = m_search->text().trimmed().isEmpty() ? m_model->index_of(m_icon) : m_model->index(0);
        m_grid->setCurrentIndex(index);
        m_grid->scrollTo(index);
        m_no_match->setVisible(m_model->rowCount() == 0);
    }

    QString m_icon;
    QColor m_color;
    QLineEdit* m_search { nullptr };
    PanelIconModel* m_model { nullptr };
    QListView* m_grid { nullptr };
    QLabel* m_no_match { nullptr };
};

void ask_for_panel(QWidget& parent, QString const& title, QString const& accept_text, TabOutline::Panel const& panel, PanelDialogFocus focus, std::function<void(PanelLook const&)> on_accept)
{
    auto* dialog = new PanelDialog(parent.window(), title, accept_text, panel, focus);
    QObject::connect(dialog, &QDialog::accepted, &parent, [dialog, on_accept = std::move(on_accept)] { on_accept(dialog->look()); });
    dialog->present();
}

void ask_for_group_name(QWidget& parent, QString const& title, QString const& accept_text, QString const& name, std::function<void(QString const&)> on_accept)
{
    auto* dialog = new NameDialog(parent.window(), title, name);
    dialog->add_buttons(accept_text);
    QObject::connect(dialog, &QDialog::accepted, &parent, [dialog, on_accept = std::move(on_accept)] { on_accept(dialog->name()); });
    dialog->present();
}

}
