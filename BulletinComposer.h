/*
 * BulletinComposer.h
 *
 * Compose / edit a BBS bulletin and save it to the pending/ store.
 *
 * Author : Sylvain Deguire (VA2OPS)
 */

#ifndef BULLETINCOMPOSER_H
#define BULLETINCOMPOSER_H

#include <QDialog>
#include "Bulletin.h"

class QLineEdit;
class QComboBox;
class QPlainTextEdit;
class QPushButton;

class BulletinComposer : public QDialog
{
    Q_OBJECT

public:
    explicit BulletinComposer(QWidget *parent = nullptr);

    // What the operator asked for when they clicked the primary button. The
    // button reads "Send" on a live Telnet session (post it over that link now)
    // and "Save" otherwise (stage it in pending/ for later).
    enum SubmitAction { SaveToPending, SendLive };

    void loadForEdit(const Bulletin &b);
    // New message with fields filled in (BBS 2.0 Compose / Reply).
    void prefill(const QString &type, const QString &to, const QString &title,
                 const QString &targetBbs);
    // The caller knows better (Node 2.0: only while in the BBS): false = Save only.
    void setLiveSendAllowed(bool on);
    Bulletin result() const { return m_result; }
    SubmitAction action() const { return m_action; }

private slots:
    void onSave();

private:
    QComboBox      *m_typeCombo;
    QLineEdit      *m_toEdit;
    QLineEdit      *m_titleEdit;
    QLineEdit      *m_targetBbsEdit;
    QLineEdit      *m_haRouteEdit;
    QPlainTextEdit *m_bodyEdit;
    QPushButton    *m_saveBtn;
    QPushButton    *m_cancelBtn;

    Bulletin m_editing;
    Bulletin m_result;
    bool m_isEdit = false;
    bool m_liveTelnet = false;            // active session is a live Telnet link
    SubmitAction m_action = SaveToPending;
};

#endif
