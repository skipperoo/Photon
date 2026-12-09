#pragma once

#include <QObject>
#include <QGuiApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointingDevice>
#include <QSettings>
#include <cmath>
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
    // Settings: pressure on/off, and how much a light touch counts
    // (0 Low, 1 Normal = linear, 2 High, 3 Very high).
    Q_PROPERTY(bool penPressureEnabled READ penPressureEnabled WRITE setPenPressureEnabled NOTIFY penSettingsChanged)
    Q_PROPERTY(int penSensitivity READ penSensitivity WRITE setPenSensitivity NOTIFY penSettingsChanged)

public:
    explicit KeyTracker(QObject *parent = nullptr)
        : QObject(parent)
    {
        if (qApp)
            qApp->installEventFilter(this);
        m_pressureEnabled = settings().value("pen/pressureEnabled", true).toBool();
        m_sensitivity = qBound(0, settings().value("pen/sensitivity", 2).toInt(), 3);
    }

    bool penPressureEnabled() const { return m_pressureEnabled; }
    void setPenPressureEnabled(bool on)
    {
        if (on == m_pressureEnabled) return;
        m_pressureEnabled = on;
        settings().setValue("pen/pressureEnabled", on);
        emit penSettingsChanged();
    }
    int penSensitivity() const { return m_sensitivity; }
    void setPenSensitivity(int level)
    {
        level = qBound(0, level, 3);
        if (level == m_sensitivity) return;
        m_sensitivity = level;
        settings().setValue("pen/sensitivity", level);
        emit penSettingsChanged();
    }

    bool altPressed() const { return m_keyAlt || m_pointerAlt; }
    bool spacePressed() const { return m_space; }
    qreal penPressure() const { return m_penPressure; }

signals:
    void altPressedChanged();
    void spacePressedChanged();
    void penPressureChanged();
    void penSettingsChanged();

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

public:
    // Also set by the remote page's pen (RemoteServer::penPressure).
    // `p` is the device's raw pressure (1 when not pressing); the brush gets
    // it through the sensitivity curve p^gamma, or 1 with pressure off.
    void setPenPressure(qreal p)
    {
        static constexpr qreal kGamma[] = {1.6, 1.0, 0.45, 0.2};
        p = m_pressureEnabled ? std::pow(qBound(0.0, p, 1.0), kGamma[m_sensitivity]) : 1.0;
        if (qFuzzyCompare(p, m_penPressure)) return;
        m_penPressure = p;
        emit penPressureChanged();
    }

private:
    static QSettings settings()
    {
        return QSettings(QSettings::IniFormat, QSettings::UserScope, "Photon", "Photon");
    }

    bool m_pressureEnabled = true;
    int m_sensitivity = 2;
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
