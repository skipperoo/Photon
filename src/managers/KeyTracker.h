#pragma once

#include <QObject>
#include <QGuiApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointingDevice>
#include <QTabletEvent>

#include "LogManager.h"
#include <QtQml/qqml.h>

class KeyTracker : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool altPressed READ altPressed NOTIFY altPressedChanged)
    // Space held (pan while a painting tool is active).
    Q_PROPERTY(bool spacePressed READ spacePressed NOTIFY spacePressedChanged)
    // Pen pressure (0..1) while a tablet pen touches; 1 otherwise. Read from
    // the tablet events themselves, which arrive before the mouse events Qt
    // makes from them, so a mouse handler reads the current pressure.
    Q_PROPERTY(qreal penPressure READ penPressure NOTIFY penPressureChanged)

public:
    explicit KeyTracker(QObject *parent = nullptr)
        : QObject(parent)
    {
        if (qApp)
            qApp->installEventFilter(this);
    }

    bool altPressed() const { return m_keyAlt || m_pointerAlt; }
    bool spacePressed() const { return m_space; }
    qreal penPressure() const { return m_penPressure; }

signals:
    void altPressedChanged();
    void spacePressedChanged();
    void penPressureChanged();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::KeyPress:
        case QEvent::KeyRelease:
            if (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Space &&
                !static_cast<QKeyEvent *>(event)->isAutoRepeat()) {
                const bool down = event->type() == QEvent::KeyPress;
                if (down != m_space) {
                    m_space = down;
                    emit spacePressedChanged();
                }
            }
            if (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Alt) {
                // Releasing the key also ends the pointer's Alt (the moves
                // made while it was held carried it).
                if (event->type() == QEvent::KeyRelease) update(m_pointerAlt, false);
                update(m_keyAlt, event->type() == QEvent::KeyPress);
            }
            break;
        // Alt can also arrive only as a modifier of the pointer events, with
        // no key event (the remote toolbox's Alt): held while the press or
        // drag carries it, released with the button.
        case QEvent::MouseButtonPress:
        case QEvent::MouseMove:
            // Diagnostics (once): a pen whose input arrives only as mouse
            // events (no tablet events, so no pressure).
            if (event->type() == QEvent::MouseButtonPress && !m_loggedPenMouse) {
                const QPointingDevice *d = static_cast<QMouseEvent *>(event)->pointingDevice();
                if (d && d->type() != QInputDevice::DeviceType::Mouse &&
                    d->type() != QInputDevice::DeviceType::TouchPad) {
                    m_loggedPenMouse = true;
                    photon::LogManager::instance()->log(
                        QStringLiteral("[ KeyTracker.h ] - press from \"%1\" (device type %2) "
                                       "arrived as a mouse event; tablet events seen: %3")
                            .arg(d->name()).arg(int(d->type())).arg(m_loggedTablet ? "yes" : "no"));
                }
            }
            update(m_pointerAlt, (static_cast<QMouseEvent *>(event)->modifiers() &
                                  Qt::AltModifier) != 0);
            break;
        case QEvent::MouseButtonRelease:
            update(m_pointerAlt, false);
            break;
        case QEvent::TabletPress:
        case QEvent::TabletMove: {
            const auto *tablet = static_cast<QTabletEvent *>(event);
            if (!m_loggedTablet) {  // diagnostics (once)
                m_loggedTablet = true;
                photon::LogManager::instance()->log(
                    QStringLiteral("[ KeyTracker.h ] - tablet events arrive: \"%1\", pressure %2")
                        .arg(tablet->pointingDevice() ? tablet->pointingDevice()->name() : QString())
                        .arg(tablet->pressure()));
            }
            // A hovering pen sends moves with no buttons: no pressure then.
            setPenPressure(tablet->buttons() != Qt::NoButton || event->type() == QEvent::TabletPress
                               ? qBound(0.0, tablet->pressure(), 1.0)
                               : 1.0);
            break;
        }
        case QEvent::TabletRelease:
            setPenPressure(1.0);
            break;
        default:
            break;
        }
        return QObject::eventFilter(obj, event);
    }

private:
    void setPenPressure(qreal p)
    {
        if (qFuzzyCompare(p, m_penPressure)) return;
        m_penPressure = p;
        emit penPressureChanged();
    }

    bool m_space = false;
    qreal m_penPressure = 1.0;
    bool m_loggedTablet = false;
    bool m_loggedPenMouse = false;
    void update(bool &flag, bool value)
    {
        if (flag == value) return;
        const bool before = altPressed();
        flag = value;
        if (altPressed() != before) emit altPressedChanged();
    }

    bool m_keyAlt = false;
    bool m_pointerAlt = false;
};
