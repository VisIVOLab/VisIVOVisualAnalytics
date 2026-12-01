#ifndef PlutoCompanionsDialog_h
#define PlutoCompanionsDialog_h

// PlutoCompanionsDialog.h
// Choose the files a PLUTO output needs beside its data (issue #585): one row
// per file (dbl.out / flt.out, grid.out, definitions.h / pluto.ini), each
// pre-filled with what the backend found and with Browse into the backend's
// own file system, the required ones marked. The backend checks the files and
// keeps them for the run folder, so the next output of the run opens without
// asking; the Inspector reopens this dialog to change them. The wording and
// the request live in app/PlutoCompanions.h.

#include "app/BackendClient.h"
#include "app/PlutoCompanions.h"

#include <QDialog>
#include <QString>
#include <QVector>

#include <optional>

class QDialogButtonBox;
class QLabel;
class QLineEdit;

class PlutoCompanionsDialog : public QDialog
{
    Q_OBJECT

public:
    /// @p preset: paths the user typed earlier, shown instead of the found
    /// ones (a refused choice is corrected, not retyped). @p allowForget adds
    /// "Forget kept files" when the backend holds a choice for the run folder.
    PlutoCompanionsDialog(const visivo::plutocompanions::Status &status,
                          const QString &backendUrl, const QString &backendToken,
                          const visivo::plutocompanions::Choice &preset, bool allowForget,
                          QWidget *parent = nullptr);

    /// What the user changed from what was shown (and whether to forget the
    /// kept files); empty when nothing was.
    visivo::plutocompanions::Choice choice() const;

    /// The open flow: @p verdict says the output at @p path does not open for
    /// want of files. Ask for them until the backend accepts a choice (its
    /// refusals are shown, the dialog comes back with what was typed) and
    /// return the verdict classifying @p path then; nullopt when the user
    /// cancels.
    static std::optional<BackendClassifyResult> askAndClassify(
            const BackendClient &client, const QString &path,
            const BackendClassifyResult &verdict, QWidget *parent);

    /// The Inspector's edit: show the files of @p path, send the choice. The
    /// choice kept, or nullopt when cancelled or nothing was changed.
    static std::optional<visivo::plutocompanions::Choice> edit(const QString &path,
                                                              const QString &backendUrl,
                                                              const QString &backendToken,
                                                              QWidget *parent);

private:
    void browse(int row);
    void refreshOk();

    struct Line
    {
        visivo::plutocompanions::Row row;
        QLineEdit *edit{ nullptr };
        QLabel *how{ nullptr };
    };

    QString m_url;
    QString m_token;
    QVector<Line> m_lines;
    QDialogButtonBox *m_buttons{ nullptr };
    bool m_forget{ false };
};

#endif   // PlutoCompanionsDialog_h
