#pragma once

#include <QApplication>
#include <QDrag>
#include <QIcon>
#include <QMouseEvent>
#include <QPersistentModelIndex>

namespace FileDrag {

void setPreview(QDrag *drag, const QIcon &icon, int count, qreal scale);

// Keep the pressed row even if the pointer crosses another item before
// reaching the drag threshold, or the selection was made in reverse order.
template<class Base>
class Source : public Base {
public:
    using Base::Base;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)
            m_pressed = this->indexAt(event->position().toPoint()).siblingAtColumn(0);
        if (event->button() == Qt::RightButton) {
            m_rightPress = event->position().toPoint();
            m_rightDown = true;
            m_rightDragOwed = false;
        }
        Base::mousePressEvent(event);
    }

    // A right-button drag starts like a left one once the pointer has
    // moved properly, so the drop target can ask copy, move or link here
    // on the release. A right press that never moves is a context menu,
    // as before.
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_rightDown && (event->buttons() & Qt::RightButton)
            && (event->position().toPoint() - m_rightPress).manhattanLength()
                >= QApplication::startDragDistance()) {
            m_rightDown = false;
            this->startDrag(Qt::CopyAction | Qt::MoveAction | Qt::LinkAction);
            // The release that ended the drag must not also become a
            // context menu, should it be delivered here after all
            m_rightDragOwed = true;
            event->accept();
            return;
        }
        Base::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::RightButton) {
            m_rightDown = false;
            if (m_rightDragOwed) {
                m_rightDragOwed = false;
                event->accept();
                return;
            }
        }
        Base::mouseReleaseEvent(event);
    }

    void dragItems(QMimeData *data, int count, Qt::DropActions actions, Qt::DropAction preferred)
    {
        const QModelIndex item = m_pressed.isValid() && this->selectionModel()->isSelected(m_pressed)
            ? QModelIndex(m_pressed) : this->currentIndex().siblingAtColumn(0);
        const QIcon icon = qvariant_cast<QIcon>(item.data(Qt::DecorationRole));
        auto *drag = new QDrag(this);
        drag->setMimeData(data);
        setPreview(drag, icon, count, this->devicePixelRatioF());
        drag->exec(actions, preferred);
    }

private:
    QPersistentModelIndex m_pressed;
    QPoint m_rightPress;
    bool m_rightDown = false;
    bool m_rightDragOwed = false;
};

} // namespace FileDrag
