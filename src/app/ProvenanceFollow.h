#ifndef ProvenanceFollow_h
#define ProvenanceFollow_h

// ProvenanceFollow.h
// Which product the Inspector's Provenance block is describing, and the moment
// that product leaves the session. The block shows a product's name and recipe;
// once Remove from Session has taken the product away, those describe nothing
// that exists, so the block has to be told to clear. Widget-free so the rule is
// tested without a window.

#include "ProductRegistry.h"

#include <QObject>
#include <QString>

class ProvenanceFollow : public QObject
{
    Q_OBJECT
public:
    explicit ProvenanceFollow(QObject *parent = nullptr) : QObject(parent)
    {
        connect(&ProductRegistry::instance(), &ProductRegistry::productRemoved, this,
                [this](const QString &removed) {
                    if (!removed.isEmpty() && removed == m_shown) {
                        m_shown.clear();
                        emit gone();
                    }
                });
    }

    /// The product now described; empty when the block shows something that is
    /// not a registered product (a tool's own settings).
    void setShown(const QString &productId) { m_shown = productId; }
    QString shown() const { return m_shown; }

signals:
    /// The product being described was removed from the session.
    void gone();

private:
    QString m_shown;
};

#endif   // ProvenanceFollow_h
