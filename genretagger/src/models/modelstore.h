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

#pragma once

#include "modelcatalogue.h"

#include <QCryptographicHash>
#include <QFile>
#include <QObject>

#include <map>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

namespace Fooyin::GenreTagger {

class Classifier;
class EffnetClassifier;

/*!
 * The downloaded models: which are there, downloading and deleting them, and
 * loading them for a scan. Lives on the main thread, one for the plugin.
 *
 * A file is downloaded as *.part and only gets its name when its size and
 * checksum are right, so an interrupted download never looks like a model.
 */
class ModelStore : public QObject
{
    Q_OBJECT

public:
    ModelStore(QString directory, std::shared_ptr<QNetworkAccessManager> network,
               ModelCatalogue catalogue = modelCatalogue(), QObject* parent = nullptr);
    //! Stops all downloads.
    ~ModelStore() override;

    [[nodiscard]] const ModelCatalogue& catalogue() const;
    [[nodiscard]] const ModelPackInfo& info(ModelPack pack) const;

    //! Rich text naming the folder of the models as a link, for a label that calls openFolder().
    [[nodiscard]] QString folderText() const;
    //! Shows the folder in the file manager; creates it if nothing was downloaded yet.
    void openFolder() const;

    [[nodiscard]] bool isInstalled(ModelPack pack) const;
    [[nodiscard]] bool isDownloading(ModelPack pack) const;
    //! Bytes of @p pack that have been downloaded.
    [[nodiscard]] qint64 downloadedBytes(ModelPack pack) const;

    //! Downloads the files of @p pack that are missing; ends with downloadFinished(), also when it is cancelled.
    void download(ModelPack pack);
    void cancelDownload(ModelPack pack);
    //! Deletes the files of @p pack. Returns an error message, empty on success.
    [[nodiscard]] QString remove(ModelPack pack);

    /*!
     * The models for a scan with @p threads threads. All windows share them;
     * they are unloaded when the last one releases them.
     */
    [[nodiscard]] std::shared_ptr<Classifier> classifier(int threads);
    //! While a returned object exists the models cannot be deleted. Held by every running scan.
    [[nodiscard]] std::shared_ptr<void> lockModels();

signals:
    //! Something changed about @p pack: its files, or the progress of its download.
    void packChanged(Fooyin::GenreTagger::ModelPack pack);
    //! @p error is empty when all files of @p pack are there.
    void downloadFinished(Fooyin::GenreTagger::ModelPack pack, const QString& error);

private:
    struct Download;

    [[nodiscard]] QString path(const ModelFile& file) const;
    [[nodiscard]] bool isInstalled(const ModelFile& file) const;
    void downloadNext(ModelPack pack);
    void onReadyRead(ModelPack pack);
    void onReplyFinished(ModelPack pack);
    void endDownload(ModelPack pack, const QString& error);

    QString m_directory;
    std::shared_ptr<QNetworkAccessManager> m_network;
    ModelCatalogue m_catalogue;
    std::map<ModelPack, std::unique_ptr<Download>> m_downloads;
    std::weak_ptr<EffnetClassifier> m_classifier;
    std::weak_ptr<void> m_lock;
};

} // namespace Fooyin::GenreTagger
