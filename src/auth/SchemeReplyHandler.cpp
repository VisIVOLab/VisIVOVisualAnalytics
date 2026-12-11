#include "SchemeReplyHandler.h"

using namespace Qt::StringLiterals;

SchemeReplyHandler::SchemeReplyHandler(QObject *parent) : QAbstractOAuthReplyHandler(parent) { }

QString SchemeReplyHandler::callback() const
{
    return u"vlva://callback"_s;
}

void SchemeReplyHandler::networkReplyFinished(QNetworkReply *)
{
    // Our own request exchanges the code and the refresh token.
}
