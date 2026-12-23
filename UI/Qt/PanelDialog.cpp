#include <UI/Qt/ChromeStyle.h>
#include <UI/Qt/NativeTextEditingLineEdit.h>
#include <UI/Qt/PanelDialog.h>
#include <UI/Qt/PanelIcons.h>
#include <UI/Qt/Theme.h>

#include <QAbstractListModel>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>

namespace Ladybird {

static constexpr int ICON_TILE_SIZE = 36;
static constexpr int ICON_COLUMNS = 10;
static constexpr int ICON_ROWS = 6;
static constexpr int SCROLL_BAR_WIDTH = 8;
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
            return QStringLiteral("Initial of the name");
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
        auto text = ChromeStyle::chrome_text(option.palette);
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
    QColor m_color;
};

static QString icon_grid_style_sheet(QColor const& background, QColor const& handle)
{
    return QStringLiteral(R"(
QListView { background: transparent; border: 0; }
QListView QScrollBar:vertical { background: %4; width: %1px; }
QListView QScrollBar::handle:vertical { background: %2; border-radius: %3px; min-height: 20px; }
QListView QScrollBar::add-line:vertical, QListView QScrollBar::sub-line:vertical { height: 0; }
QListView QScrollBar::add-page:vertical, QListView QScrollBar::sub-page:vertical { background: %4; }
)")
        .arg(SCROLL_BAR_WIDTH)
        .arg(handle.name())
        .arg(SCROLL_BAR_WIDTH / 2)
        .arg(background.name());
}

class PanelDialog final : public QDialog {
public:
    PanelDialog(QWidget* parent, QString const& title, TabOutline::Panel const& panel, PanelDialogFocus focus)
        : QDialog(parent)
        , m_icon(panel.icon)
    {
        setWindowTitle(title);
        // Shares the style of the dialog that edits bookmarks.
        setObjectName("LadybirdBookmarkDialog");

        m_name = new NativeTextEditingLineEdit(this);
        m_name->setText(panel.name);
        m_name->selectAll();
        m_search = new NativeTextEditingLineEdit(this);
        m_search->setPlaceholderText("Search in English, or type an emoji");
        m_search->installEventFilter(this);

        m_model = new PanelIconModel(panel.icon, this);
        m_grid = new QListView(this);
        m_grid->setAccessibleName("Icons");
        m_grid->setFlow(QListView::LeftToRight);
        m_grid->setWrapping(true);
        m_grid->setResizeMode(QListView::Adjust);
        m_grid->setUniformItemSizes(true);
        m_grid->setMouseTracking(true);
        m_grid->setFrameShape(QFrame::NoFrame);
        m_grid->viewport()->setAutoFillBackground(false);
        m_grid->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_grid->setItemDelegate(new PanelIconDelegate(*m_name, panel.color, m_grid));
        m_grid->setModel(m_model);
        m_grid->setFixedSize((ICON_COLUMNS * ICON_TILE_SIZE) + SCROLL_BAR_WIDTH + 2, ICON_ROWS * ICON_TILE_SIZE);
        m_no_match = new QLabel("No icon has this name.", m_grid);
        m_no_match->setAlignment(Qt::AlignCenter);
        m_no_match->setGeometry(m_grid->rect());

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        auto* accept_button = buttons->button(QDialogButtonBox::Ok);

        auto* layout = new QFormLayout(this);
        layout->setContentsMargins(20, 18, 20, 18);
        layout->setHorizontalSpacing(16);
        layout->setVerticalSpacing(12);
        layout->setSizeConstraint(QLayout::SetFixedSize);
        layout->addRow("&Name:", m_name);
        layout->addRow("&Icon:", m_search);
        layout->addRow({}, m_grid);
        layout->addRow(buttons);

        setStyleSheet(ChromeStyle::bookmark_dialog_style_sheet(palette()) + icon_grid_style_sheet(ChromeStyle::chrome_surface(palette()), Theme::chrome(*this).muted));
        // The icons of the desktop's theme can be hard to see on the browser's own.
        for (auto* button : buttons->buttons())
            button->setIcon({});

        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(m_grid, &QListView::doubleClicked, this, &QDialog::accept);
        connect(m_name, &QLineEdit::textChanged, this, [this, accept_button](QString const& name) {
            accept_button->setEnabled(!name.trimmed().isEmpty());
            m_grid->viewport()->update();
        });
        connect(m_search, &QLineEdit::textChanged, this, [this] {
            m_model->search(m_search->text().trimmed());
            select_icon();
        });
        accept_button->setEnabled(!panel.name.isEmpty());
        select_icon();
        (focus == PanelDialogFocus::Name ? m_name : m_search)->setFocus();
    }

    PanelLook look() const
    {
        auto chosen = m_grid->currentIndex();
        return { m_name->text().trimmed(), chosen.isValid() ? chosen.data(ICON_ROLE).toString() : m_icon };
    }

private:
    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == m_search && event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Down) {
            m_grid->setFocus(Qt::OtherFocusReason);
            return true;
        }
        return QDialog::eventFilter(watched, event);
    }

    // Selects the icon that the panel has, or the best match of a search.
    void select_icon()
    {
        auto index = m_search->text().trimmed().isEmpty() ? m_model->index_of(m_icon) : m_model->index(0);
        m_grid->setCurrentIndex(index);
        m_grid->scrollTo(index);
        m_no_match->setVisible(m_model->rowCount() == 0);
    }

    QString m_icon;
    QLineEdit* m_name { nullptr };
    QLineEdit* m_search { nullptr };
    PanelIconModel* m_model { nullptr };
    QListView* m_grid { nullptr };
    QLabel* m_no_match { nullptr };
};

std::optional<PanelLook> ask_for_panel(QWidget& parent, QString const& title, TabOutline::Panel const& panel, PanelDialogFocus focus)
{
    PanelDialog dialog(parent.window(), title, panel, focus);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    return dialog.look();
}

}
