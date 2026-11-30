/*
 * NodeHelpDialog.h
 *
 * Viewer for the cached "?" (help / command list) output of a BBS node. The
 * "?" output is long and rarely changes, so QtTermTCP keeps it in the BBS cache
 * and shows it here without re-asking. A Refresh button re-sends "?" over the
 * live session (RF or Telnet, exactly like typing it) and the view updates when
 * the capture completes.
 *
 * Author : Sylvain Deguire (VA2OPS)
 */

#ifndef NODEHELPDIALOG_H
#define NODEHELPDIALOG_H

#include <QDialog>
#include <QString>

class QComboBox;
class QPlainTextEdit;
class QLabel;
class QPushButton;

class NodeHelpDialog : public QDialog
{
    Q_OBJECT

public:
    explicit NodeHelpDialog(QWidget *parent = nullptr);

private slots:
    void loadSelected();
    void onRefresh();
    void onHelpUpdated(const QString &node);

private:
    void populateNodes();

    QComboBox      *m_nodeCombo;
    QPlainTextEdit *m_view;
    QLabel         *m_updatedLabel;
    QPushButton    *m_refreshBtn;
    QPushButton    *m_closeBtn;
};

// Bridges implemented in QtTermTCP.cpp (where the session globals live).
void    liveRequestNodeHelp();   // send "?" over the active session, like typing it
QString liveActiveNode();        // callsign of the active session's node, or empty

#endif // NODEHELPDIALOG_H
