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

#include "onnxruntimelibrary.h"

#include <onnxruntime_c_api.h>

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QLibrary>

#include <link.h>

#include <stdexcept>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

namespace {

[[noreturn]] void fail(const QString& message)
{
    throw std::runtime_error{message.toStdString()};
}

/*!
 * The library or program that contains this function. Not with dladdr(), which
 * would need glibc 2.34.
 */
QString ownFile()
{
    struct Search
    {
        ElfW(Addr) address;
        QString file;
    };
    Search search{.address = reinterpret_cast<ElfW(Addr)>(&ownFile), .file = {}};
    dl_iterate_phdr(
        [](dl_phdr_info* info, size_t /*size*/, void* data) {
            auto* wanted = static_cast<Search*>(data);
            for(int i{0}; i < info->dlpi_phnum; ++i) {
                const auto& segment = info->dlpi_phdr[i];
                const auto start    = info->dlpi_addr + segment.p_vaddr;
                if(segment.p_type == PT_LOAD && wanted->address >= start
                   && wanted->address < start + segment.p_memsz) {
                    wanted->file = QFile::decodeName(info->dlpi_name);
                    return 1;
                }
            }
            return 0;
        },
        &search);
    // The program itself has no name in this list.
    return search.file.isEmpty() ? QCoreApplication::applicationFilePath() : search.file;
}

const OrtApi* loadApi()
{
    const QString path = onnxRuntimePath();
    if(!QFileInfo::exists(path)) {
        fail(QCoreApplication::translate("GenreTagger", "ONNX Runtime is missing (%1). Install the Genre Tagger again, "
                                                        "including its onnxruntime folder.")
                 .arg(path));
    }
    QLibrary library{path};
    library.setLoadHints(QLibrary::PreventUnloadHint);
    if(!library.load()) {
        fail(QCoreApplication::translate("GenreTagger", "ONNX Runtime could not be loaded: %1").arg(library.errorString()));
    }
    using GetApiBase = const OrtApiBase* (*)();
    const auto base  = reinterpret_cast<GetApiBase>(library.resolve("OrtGetApiBase"));
    const auto* api  = base ? base()->GetApi(ORT_API_VERSION) : nullptr;
    if(!api) {
        fail(QCoreApplication::translate("GenreTagger", "%1 is not the ONNX Runtime version this plugin needs.").arg(path));
    }
    return api;
}

} // namespace

QString onnxRuntimePath()
{
    return QFileInfo{ownFile()}.absolutePath() + u"/onnxruntime/libonnxruntime.so"_s;
}

const OrtApi& onnxRuntimeApi()
{
    // Thread-safe, and tried again after a failure.
    static const OrtApi* api = loadApi();
    return *api;
}

} // namespace Fooyin::GenreTagger
