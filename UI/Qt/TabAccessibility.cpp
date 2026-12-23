#include <UI/Qt/TabAccessibility.h>

#include <QAccessibleInterface>
#include <QAccessibleWidget>
#include <QHash>
#include <QPointer>
#include <QTimer>
#include <QWidget>

namespace Ladybird {

static PaintedItems* painted_items_of(QObject* object)
{
    return dynamic_cast<PaintedItems*>(object);
}

class PaintedItemAccessible final
    : public QAccessibleInterface
    , public QAccessibleActionInterface
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    , public QAccessibleAttributesInterface
#endif
{
public:
    PaintedItemAccessible(QWidget& widget, PaintedItems::Id id)
        : m_widget(&widget)
        , m_id(id)
    {
    }

    virtual bool isValid() const override { return item().has_value(); }
    virtual QObject* object() const override { return nullptr; }
    virtual QWindow* window() const override { return m_widget ? m_widget->window()->windowHandle() : nullptr; }
    virtual QAccessibleInterface* parent() const override { return QAccessible::queryAccessibleInterface(m_widget); }
    virtual QAccessibleInterface* child(int) const override { return nullptr; }
    virtual QAccessibleInterface* childAt(int, int) const override { return nullptr; }
    virtual int childCount() const override { return 0; }
    virtual int indexOfChild(QAccessibleInterface const*) const override { return -1; }

    virtual QString text(QAccessible::Text text) const override
    {
        auto const found = item();
        if (!found.has_value())
            return {};
        if (text == QAccessible::Name)
            return found->name;
        return text == QAccessible::Description ? found->description : QString {};
    }
    virtual void setText(QAccessible::Text, QString const&) override { }

    virtual QRect rect() const override
    {
        auto const found = item();
        if (!found.has_value() || found->rect.isEmpty())
            return {};
        return { m_widget->mapToGlobal(found->rect.topLeft()), found->rect.size() };
    }

    virtual QAccessible::Role role() const override
    {
        auto const found = item();
        return found.has_value() ? found->role : QAccessible::NoRole;
    }

    virtual QAccessible::State state() const override
    {
        auto const found = item();
        QAccessible::State state;
        if (!found.has_value()) {
            state.invalid = true;
            return state;
        }
        state = found->state;
        state.focusable = true;
        state.focused = items()->focused_painted_item() == m_id;
        state.invisible = found->rect.isEmpty() || !m_widget->isVisible();
        state.offscreen = state.invisible || !m_widget->rect().intersects(found->rect);
        return state;
    }

    virtual void* interface_cast(QAccessible::InterfaceType type) override
    {
        if (type == QAccessible::ActionInterface)
            return static_cast<QAccessibleActionInterface*>(this);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if (type == QAccessible::AttributesInterface)
            return static_cast<QAccessibleAttributesInterface*>(this);
#endif
        return nullptr;
    }

    virtual QStringList actionNames() const override
    {
        auto const found = item();
        QStringList names { pressAction() };
        if (found.has_value() && found->has_menu)
            names.append(showMenuAction());
        return names;
    }

    virtual void doAction(QString const& name) override
    {
        if (!m_widget || !actionNames().contains(name))
            return;
        // NB: A menu runs an event loop of its own, which would keep the caller waiting for as long as it is open.
        QTimer::singleShot(0, m_widget, [widget = m_widget, id = m_id, action = name == showMenuAction() ? PaintedItems::Action::ShowMenu : PaintedItems::Action::Press] {
            if (auto* items = painted_items_of(widget); items && items->painted_item(id).has_value())
                items->act_on_painted_item(id, action);
        });
    }
    virtual QStringList keyBindingsForAction(QString const&) const override { return {}; }

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    virtual QList<QAccessible::Attribute> attributeKeys() const override { return { QAccessible::Attribute::Custom }; }
    virtual QVariant attributeValue(QAccessible::Attribute key) const override
    {
        auto const found = item();
        if (key != QAccessible::Attribute::Custom || !found.has_value() || !found->position)
            return {};
        QHash<QString, QString> values { { "posinset", QString::number(found->position) }, { "setsize", QString::number(found->item_count) } };
        if (found->level)
            values.insert("level", QString::number(found->level));
        return QVariant::fromValue(values);
    }
#endif

private:
    PaintedItems* items() const { return painted_items_of(m_widget); }
    std::optional<PaintedItems::Item> item() const
    {
        auto* items = this->items();
        return items ? items->painted_item(m_id) : std::nullopt;
    }

    QPointer<QWidget> m_widget;
    PaintedItems::Id m_id { 0 };
};

class PaintedItemsAccessible final : public QAccessibleWidget {
public:
    explicit PaintedItemsAccessible(QWidget& widget)
        : QAccessibleWidget(&widget, QAccessible::PageTabList)
    {
    }

    virtual ~PaintedItemsAccessible() override
    {
        for (auto id : m_children)
            QAccessible::deleteAccessibleInterface(id);
    }

    virtual QString text(QAccessible::Text text) const override
    {
        auto* items = this->items();
        return text == QAccessible::Name && items ? items->painted_items_name() : QAccessibleWidget::text(text);
    }

    virtual int childCount() const override
    {
        auto* items = this->items();
        return items ? static_cast<int>(items->painted_items().size()) : 0;
    }

    virtual QAccessibleInterface* child(int index) const override
    {
        auto* items = this->items();
        auto const ids = items ? items->painted_items() : QList<PaintedItems::Id> {};
        return index >= 0 && index < ids.size() ? interface_of(ids[index]) : nullptr;
    }

    virtual int indexOfChild(QAccessibleInterface const* child) const override
    {
        auto* items = this->items();
        if (!items || !child)
            return -1;
        auto id = m_children.key(QAccessible::uniqueId(const_cast<QAccessibleInterface*>(child)), 0);
        return id ? static_cast<int>(items->painted_items().indexOf(id)) : -1;
    }

    virtual QAccessibleInterface* childAt(int x, int y) const override
    {
        auto* items = this->items();
        if (!items)
            return nullptr;
        auto position = widget()->mapFromGlobal(QPoint(x, y));
        for (auto id : items->painted_items()) {
            if (auto item = items->painted_item(id); item.has_value() && item->rect.contains(position))
                return interface_of(id);
        }
        return nullptr;
    }

    virtual QAccessibleInterface* focusChild() const override
    {
        auto* items = this->items();
        auto id = items ? items->focused_painted_item() : 0;
        return id ? interface_of(id) : nullptr;
    }

    QAccessibleInterface* interface_of(PaintedItems::Id id) const
    {
        if (auto it = m_children.constFind(id); it != m_children.constEnd())
            return QAccessible::accessibleInterface(*it);
        auto* child = new PaintedItemAccessible(*widget(), id);
        m_children.insert(id, QAccessible::registerAccessibleInterface(child));
        return child;
    }

    // NB: Qt's event for a list whose items changed is malformed on Linux, so each item is reported.
    void report_changed_items()
    {
        auto* items = this->items();
        auto const ids = items ? items->painted_items() : QList<PaintedItems::Id> {};
        for (auto it = m_children.begin(); it != m_children.end();) {
            if (ids.contains(it.key())) {
                ++it;
                continue;
            }
            QAccessibleEvent event(QAccessible::accessibleInterface(it.value()), QAccessible::ObjectDestroyed);
            QAccessible::updateAccessibility(&event);
            QAccessible::deleteAccessibleInterface(it.value());
            it = m_children.erase(it);
        }
        for (auto id : ids) {
            if (m_children.contains(id))
                continue;
            QAccessibleEvent event(interface_of(id), QAccessible::ObjectCreated);
            QAccessible::updateAccessibility(&event);
        }
    }

private:
    PaintedItems* items() const { return painted_items_of(widget()); }

    mutable QHash<PaintedItems::Id, QAccessible::Id> m_children;
};

static QAccessibleInterface* painted_items_factory(QString const&, QObject* object)
{
    if (auto* widget = qobject_cast<QWidget*>(object); widget && painted_items_of(widget))
        return new PaintedItemsAccessible(*widget);
    return nullptr;
}

void install_painted_items_accessibility()
{
    static bool installed = false;
    if (!installed)
        QAccessible::installFactory(painted_items_factory);
    installed = true;
}

static PaintedItemsAccessible* active_interface_of(QWidget& widget)
{
    return QAccessible::isActive() ? dynamic_cast<PaintedItemsAccessible*>(QAccessible::queryAccessibleInterface(&widget)) : nullptr;
}

void painted_items_changed(QWidget& widget)
{
    if (auto* accessible = active_interface_of(widget))
        accessible->report_changed_items();
}

void painted_item_focused(QWidget& widget, PaintedItems::Id id)
{
    auto* accessible = active_interface_of(widget);
    if (!accessible || !id)
        return;
    QAccessibleEvent event(accessible->interface_of(id), QAccessible::Focus);
    QAccessible::updateAccessibility(&event);
}

// NB: The states given are those that changed. Their new values are read from the item.
static void painted_item_state_changed(QWidget& widget, PaintedItems::Id id, QAccessible::State changed)
{
    auto* accessible = active_interface_of(widget);
    if (!accessible || !id)
        return;
    QAccessibleStateChangeEvent event(accessible->interface_of(id), changed);
    QAccessible::updateAccessibility(&event);
}

void painted_item_fold_changed(QWidget& widget, PaintedItems::Id id)
{
    QAccessible::State changed;
    changed.expanded = true;
    changed.collapsed = true;
    painted_item_state_changed(widget, id, changed);
}

void painted_item_selection_changed(QWidget& widget, PaintedItems::Id id)
{
    QAccessible::State changed;
    changed.selected = true;
    painted_item_state_changed(widget, id, changed);
}

void announce(QWidget& widget, QString const& message)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (!QAccessible::isActive())
        return;
    QAccessibleAnnouncementEvent event(&widget, message);
    QAccessible::updateAccessibility(&event);
#else
    (void)widget;
    (void)message;
#endif
}

}
