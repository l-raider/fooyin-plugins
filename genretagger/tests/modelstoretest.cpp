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

// Downloading models from a local server.

#include "analysis/classifier.h"
#include "models/modelstore.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include <map>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {
namespace {

//! Answers GET requests with the given files, everything else with 404.
class TestServer : public QTcpServer
{
public:
    TestServer()
    {
        EXPECT_TRUE(listen(QHostAddress::LocalHost));
        QObject::connect(this, &QTcpServer::newConnection, this, [this]() {
            QTcpSocket* socket = nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
                const QString path = QString::fromUtf8(socket->readAll().split(' ').value(1));
                ++requests;
                if(!files.contains(path)) {
                    socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                }
                else {
                    const QByteArray body = files.at(path);
                    socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\n\r\n");
                    socket->write(stall ? body.first(body.size() / 2) : body);
                }
                if(!stall) {
                    socket->disconnectFromHost();
                }
            });
        });
    }

    [[nodiscard]] ModelFile file(const QString& name, const QByteArray& content)
    {
        files[u'/' + name] = content;
        return {.name   = name,
                .url    = u"http://127.0.0.1:%1/%2"_s.arg(serverPort()).arg(name),
                .size   = content.size(),
                .sha256 = QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex()};
    }

    std::map<QString, QByteArray> files;
    bool stall{false}; //!< Send half of a file and keep the connection open
    int requests{0};
};

class ModelStoreTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_catalogue = {{.pack    = ModelPack::Effnet,
                        .name    = u"One"_s,
                        .purpose = {},
                        .files   = {m_server.file(u"one.onnx"_s, QByteArray(100000, 'a'))}},
                       {.pack    = ModelPack::BasicMoods,
                        .name    = u"Two"_s,
                        .purpose = {},
                        .files   = {m_server.file(u"two.onnx"_s, "second"), m_server.file(u"three.onnx"_s, "third")}}};
    }

    [[nodiscard]] std::unique_ptr<ModelStore> makeStore() const
    {
        return std::make_unique<ModelStore>(m_directory, std::make_shared<QNetworkAccessManager>(), m_catalogue);
    }

    //! Downloads @p pack and returns the error message.
    static QString download(ModelStore& store, ModelPack pack)
    {
        QSignalSpy finished{&store, &ModelStore::downloadFinished};
        store.download(pack);
        EXPECT_TRUE(!finished.isEmpty() || finished.wait(5000));
        EXPECT_EQ(finished.size(), 1);
        EXPECT_FALSE(store.isDownloading(pack));
        return finished.value(0).value(1).toString();
    }

    [[nodiscard]] QStringList filesOnDisk() const
    {
        return QDir{m_directory}.entryList(QDir::Files, QDir::Name);
    }

    QTemporaryDir m_dir;
    QString m_directory{m_dir.filePath(u"genretagger/models"_s)};
    TestServer m_server;
    ModelCatalogue m_catalogue;
};

TEST_F(ModelStoreTest, DownloadsAllFilesOfAPack)
{
    const auto store = makeStore();
    EXPECT_FALSE(store->isInstalled(ModelPack::BasicMoods));
    EXPECT_EQ(download(*store, ModelPack::BasicMoods), QString{});
    EXPECT_TRUE(store->isInstalled(ModelPack::BasicMoods));
    EXPECT_FALSE(store->isInstalled(ModelPack::Effnet));
    EXPECT_EQ(filesOnDisk(), (QStringList{u"three.onnx"_s, u"two.onnx"_s}));
    EXPECT_EQ(store->downloadedBytes(ModelPack::BasicMoods), 11);

    QFile file{QDir{m_directory}.filePath(u"two.onnx"_s)};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), "second");
    EXPECT_TRUE(makeStore()->isInstalled(ModelPack::BasicMoods)) << "still there after a restart";
}

TEST_F(ModelStoreTest, OnlyDownloadsWhatIsMissing)
{
    const auto store = makeStore();
    ASSERT_EQ(download(*store, ModelPack::BasicMoods), QString{});
    ASSERT_TRUE(QFile::remove(QDir{m_directory}.filePath(u"three.onnx"_s)));
    EXPECT_FALSE(store->isInstalled(ModelPack::BasicMoods));
    m_server.requests = 0;
    EXPECT_EQ(download(*store, ModelPack::BasicMoods), QString{});
    EXPECT_EQ(m_server.requests, 1);
}

TEST_F(ModelStoreTest, RejectsOtherContent)
{
    const auto store = makeStore();
    for(const QByteArray& content : {QByteArray(100000, 'b'), QByteArray(99999, 'a'), QByteArray(100001, 'a')}) {
        m_server.files[u"/one.onnx"_s] = content;
        EXPECT_FALSE(download(*store, ModelPack::Effnet).isEmpty()) << content.size();
        EXPECT_FALSE(store->isInstalled(ModelPack::Effnet));
        EXPECT_TRUE(filesOnDisk().isEmpty());
    }
}

TEST_F(ModelStoreTest, ReportsServerAndNetworkErrors)
{
    const auto store = makeStore();
    m_server.files.clear();
    EXPECT_FALSE(download(*store, ModelPack::Effnet).isEmpty()) << "not found";
    m_server.close();
    EXPECT_FALSE(download(*store, ModelPack::Effnet).isEmpty()) << "no server";
    EXPECT_TRUE(filesOnDisk().isEmpty());
}

TEST_F(ModelStoreTest, ReportsThatItCannotWrite)
{
    QFile blocker{m_dir.filePath(u"genretagger"_s)};
    ASSERT_TRUE(blocker.open(QIODevice::WriteOnly));
    EXPECT_FALSE(download(*makeStore(), ModelPack::Effnet).isEmpty());
}

TEST_F(ModelStoreTest, CancellingOrClosingLeavesNothingBehind)
{
    m_server.stall = true;
    for(const bool close : {false, true}) {
        auto store = makeStore();
        QSignalSpy finished{store.get(), &ModelStore::downloadFinished};
        store->download(ModelPack::Effnet);
        ASSERT_TRUE(QTest::qWaitFor([&] { return store->downloadedBytes(ModelPack::Effnet) > 0; }));
        EXPECT_EQ(filesOnDisk(), QStringList{u"one.onnx.part"_s});
        if(close) {
            store.reset();
        }
        else {
            store->cancelDownload(ModelPack::Effnet);
            EXPECT_FALSE(store->isDownloading(ModelPack::Effnet));
            EXPECT_FALSE(store->isInstalled(ModelPack::Effnet));
            EXPECT_TRUE(finished.isEmpty());
        }
        EXPECT_TRUE(filesOnDisk().isEmpty());
    }

    m_server.stall = false;
    EXPECT_EQ(download(*makeStore(), ModelPack::Effnet), QString{}) << "can be started again";
}

TEST_F(ModelStoreTest, ModelsInUseAreNotDeleted)
{
    const auto store = makeStore();
    ASSERT_EQ(download(*store, ModelPack::Effnet), QString{});
    auto lock   = store->lockModels();
    auto second = store->lockModels();
    EXPECT_FALSE(store->remove(ModelPack::Effnet).isEmpty());
    lock.reset();
    EXPECT_FALSE(store->remove(ModelPack::Effnet).isEmpty()) << "another scan is still running";
    EXPECT_TRUE(store->isInstalled(ModelPack::Effnet));
    second.reset();
    EXPECT_EQ(store->remove(ModelPack::Effnet), QString{});
    EXPECT_FALSE(store->isInstalled(ModelPack::Effnet));
}

TEST_F(ModelStoreTest, WindowsShareTheLoadedModels)
{
    const auto store = makeStore();
    auto first       = store->classifier(2);
    EXPECT_EQ(store->classifier(2), first);
    EXPECT_NE(store->classifier(1), first) << "another number of threads";
    const std::weak_ptr<Classifier> released = first;
    first.reset();
    EXPECT_TRUE(released.expired());
}

TEST(ModelCatalogue, IsComplete)
{
    const ModelCatalogue catalogue = modelCatalogue();
    ASSERT_EQ(catalogue.size(), static_cast<qsizetype>(AllModelPacks.size()));
    for(const ModelPackInfo& info : catalogue) {
        for(const ModelFile& file : info.files) {
            EXPECT_TRUE(file.url.startsWith(u"https://essentia.upf.edu/"_s));
            EXPECT_TRUE(file.url.endsWith(file.name));
            EXPECT_EQ(file.sha256.size(), 64);
            EXPECT_GT(file.size, 0);
        }
    }
}

} // namespace
} // namespace Fooyin::GenreTagger
