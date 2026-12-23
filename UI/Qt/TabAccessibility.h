#pragma once

#include <QAccessible>
#include <QList>
#include <QRect>
#include <QString>

#include <optional>

class QWidget;

namespace Ladybird {

// The items that a widget paints itself, such as tabs, the headers of groups and the buttons of panels. Assistive
// technologies see each one as a control of its own.
class PaintedItems {
public:
    using Id = qint64;

    struct Item {
        QString name;
        QString description;
        // In the coordinates of the widget, or empty for an item that is not shown.
        QRect rect;
        QAccessible::Role role { QAccessible::Button };
        QAccessible::State state;
        bool has_menu { false };
        // Counted from 1 among the items shown, or 0 for an item that is not shown.
        int position { 0 };
        int item_count { 0 };
        int level { 0 };
    };

    enum class Action : quint8 {
        Press,
        ShowMenu,
    };

    virtual ~PaintedItems() = default;

    virtual QString painted_items_name() const = 0;
    virtual QList<Id> painted_items() const = 0;
    virtual std::optional<Item> painted_item(Id) const = 0;
    // Returns the item that keys act on, or 0 while the widget doesn't have the focus.
    virtual Id focused_painted_item() const { return 0; }
    virtual void act_on_painted_item(Id, Action) = 0;
};

// Makes the items of widgets accessible. Call this before the first of these widgets is created.
void install_painted_items_accessibility();

// Tell assistive technologies about a change. They do nothing if none is running.
void painted_items_changed(QWidget&);
void painted_item_focused(QWidget&, PaintedItems::Id);
void painted_item_fold_changed(QWidget&, PaintedItems::Id);
void painted_item_selection_changed(QWidget&, PaintedItems::Id);
void announce(QWidget&, QString const& message);

}
