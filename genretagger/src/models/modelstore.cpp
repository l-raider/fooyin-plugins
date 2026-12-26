/*
 * Fooyin Genre Tagger Plugin
 * Copyright © 2026
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "modelstore.h"

#include "analysis/effnetclassifier.h"

#include <utils/fileutils.h>

#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

#include <algorithm>
#include <chrono>
#include <exception>
#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

struct ModelStore::Download
{
    ~Download()
    {
        // Deleted right away: the plugin's code may be gone before the event loop gets to it.
        if(reply) {
            QObject::disconnect(reply, nullptr, nullptr, nullptr);
            delete reply;
        }
        if(part.isOpen()) {
            part.close();
            part.remove();
        }
    }

    ModelFile file;
    QFile part;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    QNetworkReply* reply{nullptr};
    QString error; //!< Why the plugin itself aborted the reply
};

ModelStore::ModelStore(QString directory, std::shared_ptr<QNetworkAccessManager> network, ModelCatalogue catalogue,
                       QObject* parent)
    : QObject{parent}
    , m_directory{std::move(directory)}
    , m_network{std::move(network)}
    , m_catalogue{std::move(catalogue)}
{ }

ModelStore::~ModelStore() = default;

const ModelCatalogue& ModelStore::catalogue() const
{
    return m_catalogue;
}

const ModelPackInfo& ModelStore::info(ModelPack pack) const
{
    return *std::ranges::find(m_catalogue, pack, &ModelPackInfo::pack);
}

QString ModelStore::path(const ModelFile& file) const
{
    return QDir{m_directory}.filePath(file.name);
}

bool ModelStore::isInstalled(const ModelFile& file) const
{
    // The checksum was compared before the file got this name.
    const QFileInfo info{path(file)};
    return info.isFile() && info.size() == file.size;
}

QString ModelStore::folderText() const
{
    const QString folder = QDir{m_directory}.absolutePath();
    return tr("Download folder: %1")
        .arg(u"<a href=\"%1\">%2</a>"_s.arg(QString::fromUtf8(QUrl::fromLocalFile(folder).toEncoded()),
                                            QDir::toNativeSeparators(folder).toHtmlEscaped()));
}

void ModelStore::openFolder() const
{
    QDir{}.mkpath(m_directory);
    Utils::File::openDirectory(QDir{m_directory}.absolutePath());
}

bool ModelStore::isInstalled(ModelPack pack) const
{
    return std::ranges::all_of(info(pack).files, [this](const ModelFile& file) { return isInstalled(file); });
}

bool ModelStore::isDownloading(ModelPack pack) const
{
    return m_downloads.contains(pack);
}

qint64 ModelStore::downloadedBytes(ModelPack pack) const
{
    qint64 bytes{0};
    for(const ModelFile& file : info(pack).files) {
        bytes += isInstalled(file) ? file.size : 0;
    }
    if(const auto download = m_downloads.find(pack); download != m_downloads.cend()) {
        bytes += download->second->part.pos();
    }
    return bytes;
}

void ModelStore::download(ModelPack pack)
{
    if(!isDownloading(pack)) {
        downloadNext(pack);
    }
}

void ModelStore::downloadNext(ModelPack pack)
{
    const QList<ModelFile>& files = info(pack).files;
    const auto missing = std::ranges::find_if(files, [this](const ModelFile& file) { return !isInstalled(file); });
    if(missing == files.cend()) {
        endDownload(pack, {});
        return;
    }

    auto& download = m_downloads[pack];
    download       = std::make_unique<Download>();
    download->file = *missing;
    download->part.setFileName(path(*missing) + u".part"_s);
    if(!QDir{}.mkpath(m_directory) || !download->part.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        endDownload(pack, tr("Could not write %1: %2").arg(download->part.fileName(), download->part.errorString()));
        return;
    }

    QNetworkRequest request{QUrl{missing->url}};
    request.setTransferTimeout(std::chrono::seconds{30}); // without any data
    download->reply = m_network->get(request);
    QObject::connect(download->reply, &QNetworkReply::readyRead, this, [this, pack]() { onReadyRead(pack); });
    QObject::connect(download->reply, &QNetworkReply::finished, this, [this, pack]() { onReplyFinished(pack); });
    emit packChanged(pack);
}

void ModelStore::onReadyRead(ModelPack pack)
{
    Download& download    = *m_downloads.at(pack);
    const QByteArray data = download.reply->readAll();
    if(!download.error.isEmpty() || download.reply->error() != QNetworkReply::NoError) {
        return;
    }
    if(download.part.pos() + data.size() > download.file.size) {
        download.error = tr("The server sent another file than expected.");
    }
    else if(download.part.write(data) != data.size() || !download.part.flush()) {
        download.error = tr("Could not write %1: %2").arg(download.part.fileName(), download.part.errorString());
    }
    if(!download.error.isEmpty()) {
        download.reply->abort(); // leads to onReplyFinished()
        return;
    }
    download.hash.addData(data);
    emit packChanged(pack);
}

void ModelStore::onReplyFinished(ModelPack pack)
{
    Download& download = *m_downloads.at(pack);
    if(download.reply->bytesAvailable() > 0) {
        onReadyRead(pack);
    }
    // This is called by the reply, so it has to outlive the download.
    QNetworkReply* reply = std::exchange(download.reply, nullptr);
    reply->deleteLater();

    if(!download.error.isEmpty()) {
        endDownload(pack, QString{download.error});
        return;
    }
    if(reply->error() != QNetworkReply::NoError) {
        endDownload(pack, reply->error() == QNetworkReply::OperationCanceledError
                              ? tr("The server does not answer.")
                              : reply->errorString());
        return;
    }
    if(download.part.pos() != download.file.size || download.hash.result().toHex() != download.file.sha256) {
        endDownload(pack, tr("The server sent another file than expected."));
        return;
    }

    download.part.close();
    const QString target = path(download.file);
    QFile::remove(target); // of the wrong size
    if(!download.part.rename(target)) {
        const QString error = tr("Could not write %1: %2").arg(target, download.part.errorString());
        download.part.remove();
        endDownload(pack, error);
        return;
    }
    downloadNext(pack);
}

void ModelStore::endDownload(ModelPack pack, const QString& error)
{
    m_downloads.erase(pack);
    emit packChanged(pack);
    emit downloadFinished(pack, error);
}

void ModelStore::cancelDownload(ModelPack pack)
{
    if(isDownloading(pack)) {
        endDownload(pack, tr("The download was cancelled."));
    }
}

QString ModelStore::remove(ModelPack pack)
{
    if(!m_lock.expired()) {
        return tr("The models are being used by a scan.");
    }
    QString error;
    for(const ModelFile& file : info(pack).files) {
        QFile model{path(file)};
        if(model.exists() && !model.remove()) {
            error = tr("Could not delete %1: %2").arg(model.fileName(), model.errorString());
        }
    }
    emit packChanged(pack);
    return error;
}

std::shared_ptr<Classifier> ModelStore::classifier(int threads)
{
    auto current = m_classifier.lock();
    if(!current || current->threads() != threads) {
        current      = std::make_shared<EffnetClassifier>(m_directory, threads);
        m_classifier = current;
    }
    return current;
}

std::shared_ptr<void> ModelStore::lockModels()
{
    auto lock = m_lock.lock();
    if(!lock) {
        lock   = std::make_shared<int>(0);
        m_lock = lock;
    }
    return lock;
}

} // namespace Fooyin::GenreTagger

#include "moc_modelstore.cpp"
