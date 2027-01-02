#include "Widgets/ChoiceDelegate.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>

#include <algorithm>
#include <functional>
#include <utility>

#include "Models/LineListModel.h"

namespace {

constexpr int ArrowWidth = 18;

bool hasChoices(const QModelIndex& index)
{
    return (index.flags() & Qt::ItemIsEditable) && (index.flags() & Qt::ItemIsEnabled)
        && !index.data(LineListModel::ChoicesRole).toStringList().isEmpty();
}

// Tells when a combo box's list closes, after any choice has been handled
class PopupWatcher : public QObject
{
public:
    PopupWatcher(QComboBox* combo, std::function<void()> closed)
        : QObject(combo)
        , m_closed(std::move(closed))
    {
        combo->view()->window()->installEventFilter(this);
    }

    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::Hide)
            QTimer::singleShot(0, this, m_closed);
        return QObject::eventFilter(object, event);
    }

private:
    std::function<void()> m_closed;
};

} // namespace

void ChoiceDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    if (!hasChoices(index)) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }
    const QWidget* widget = option.widget;
    const QStyle* style = widget ? widget->style() : QApplication::style();
    QStyleOptionViewItem cell = option;
    initStyleOption(&cell, index);
    style->drawPrimitive(QStyle::PE_PanelItemViewItem, &cell, painter, widget);

    QStyleOptionViewItem text = option;
    text.rect.setWidth(std::max(0, option.rect.width() - ArrowWidth));
    QStyledItemDelegate::paint(painter, text, index);

    QStyleOption arrow;
    arrow.rect = QRect(0, 0, 10, 10);
    arrow.rect.moveCenter(QPoint(option.rect.right() - ArrowWidth / 2, option.rect.center().y()));
    arrow.state = QStyle::State_Enabled;
    arrow.palette = option.palette;
    const QColor color = option.palette.color(
        option.state & QStyle::State_Selected ? QPalette::HighlightedText : QPalette::Text);
    for (const auto role : { QPalette::ButtonText, QPalette::WindowText, QPalette::Text })
        arrow.palette.setColor(role, color);
    style->drawPrimitive(QStyle::PE_IndicatorArrowDown, &arrow, painter, widget);
}

QSize ChoiceDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    const QSize size = QStyledItemDelegate::sizeHint(option, index);
    return hasChoices(index) ? size + QSize(ArrowWidth, 0) : size;
}

bool ChoiceDelegate::editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option,
    const QModelIndex& index)
{
    // On release, and only for a plain click, so rows can still be selected by dragging or
    // with Ctrl and Shift
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease) {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        const bool plain = mouse->button() == Qt::LeftButton && mouse->modifiers() == Qt::NoModifier;
        if (event->type() == QEvent::MouseButtonPress) {
            m_pressed = plain && hasChoices(index) ? QPersistentModelIndex(index) : QPersistentModelIndex();
        } else {
            const bool clicked = plain && m_pressed.isValid() && m_pressed == index;
            m_pressed = QPersistentModelIndex();
            auto* view = qobject_cast<QAbstractItemView*>(const_cast<QWidget*>(option.widget));
            if (clicked && view)
                QTimer::singleShot(0, view, [view, cell = QPersistentModelIndex(index)] {
                    if (cell.isValid())
                        view->edit(cell);
                });
        }
    }
    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

QWidget* ChoiceDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    const QStringList choices = index.data(LineListModel::ChoicesRole).toStringList();
    if (choices.isEmpty())
        return QStyledItemDelegate::createEditor(parent, option, index);

    auto* combo = new QComboBox(parent);
    combo->addItems(choices);
    // Picking an item is the whole edit
    connect(combo, &QComboBox::activated, this, [this, combo] {
        auto* self = const_cast<ChoiceDelegate*>(this);
        emit self->commitData(combo);
        emit self->closeEditor(combo);
    });
    QTimer::singleShot(0, combo, [this, combo] {
        combo->showPopup();
        // Closing the list without picking anything ends the edit too
        new PopupWatcher(combo, [this, combo] { emit const_cast<ChoiceDelegate*>(this)->closeEditor(combo); });
    });
    return combo;
}

void ChoiceDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
    if (auto* combo = qobject_cast<QComboBox*>(editor))
        combo->setCurrentText(index.data(Qt::EditRole).toString());
    else
        QStyledItemDelegate::setEditorData(editor, index);
}

void ChoiceDelegate::setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const
{
    if (auto* combo = qobject_cast<QComboBox*>(editor))
        model->setData(index, combo->currentText());
    else
        QStyledItemDelegate::setModelData(editor, model, index);
}
