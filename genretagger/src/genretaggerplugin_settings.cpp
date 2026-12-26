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

#include "genretaggerplugin_settings.h"

#include "genretaggerdefs.h"
#include "models/modelstore.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFontDatabase>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

namespace {

//! Wrapped text that the dialog's initial height allows for.
QLabel* wrappedLabel(const QString& text, QWidget* parent)
{
    constexpr int Width = 440;
    auto* label         = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setMinimumWidth(Width);
    label->ensurePolished();
    label->setMinimumHeight(label->heightForWidth(Width));
    return label;
}

} // namespace

GenreTaggerSettingsDialog::GenreTaggerSettingsDialog(ModelStore* models, QWidget* parent)
    : QDialog{parent}
    , m_models{models}
    , m_existingTags{new QComboBox(this)}
    , m_autoConcurrency{new QCheckBox(tr("Auto (use all CPU cores)"), this)}
    , m_concurrencySlider{new QSlider(Qt::Horizontal, this)}
    , m_concurrencyValueLabel{new QLabel(this)}
{
    setWindowTitle(tr("Genre Tagger Settings"));
    setModal(true);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    auto* licences = buttons->addButton(tr("Licences…"), QDialogButtonBox::HelpRole);
    licences->setObjectName(u"licences"_s);
    licences->setAutoDefault(false);
    QObject::connect(licences, &QPushButton::clicked, this, &GenreTaggerSettingsDialog::showLicences);
    QObject::connect(buttons, &QDialogButtonBox::accepted, this, &GenreTaggerSettingsDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, this, &GenreTaggerSettingsDialog::reject);

    // Two columns: one would be too high for a small screen.
    auto* left = new QVBoxLayout;
    left->addWidget(createModelsGroup());
    left->addWidget(createConcurrencyGroup());
    left->addStretch();
    auto* right = new QVBoxLayout;
    right->addWidget(createDetectionGroup());
    right->addWidget(createMinimumsGroup());
    right->addStretch();
    auto* columns = new QHBoxLayout;
    columns->addLayout(left);
    columns->addLayout(right);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(columns);
    mainLayout->addWidget(buttons);
}

QGroupBox* GenreTaggerSettingsDialog::createModelsGroup()
{
    auto* group  = new QGroupBox(tr("Models"), this);
    auto* layout = new QGridLayout(group);
    layout->setColumnStretch(0, 1);

    int line{0};
    for(const ModelPackInfo& info : m_models->catalogue()) {
        const ModelPack pack = info.pack;
        const QString id     = QString::number(static_cast<int>(pack));
        ModelRow& row        = m_modelRows[pack];

        auto* name = new QLabel(
            u"<b>%1</b> (%2)<br>%3"_s.arg(info.name, QLocale{}.formattedDataSize(info.size(), 1, QLocale::DataSizeSIFormat),
                                          info.purpose),
            this);
        row.state = new QLabel(this);
        row.state->setObjectName(u"modelState"_s + id);
        row.state->setWordWrap(true);
        row.state->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        row.progress = new QProgressBar(this);
        row.progress->setRange(0, 100);
        row.download = new QPushButton(tr("Download"), this);
        row.download->setObjectName(u"modelDownload"_s + id);
        row.cancel = new QPushButton(tr("Cancel"), this);
        row.cancel->setObjectName(u"modelCancel"_s + id);
        row.remove = new QPushButton(tr("Delete"), this);
        row.remove->setObjectName(u"modelDelete"_s + id);

        layout->addWidget(name, line, 0);
        layout->addWidget(row.state, line, 1);
        layout->addWidget(row.progress, line, 1);
        for(QPushButton* button : {row.download, row.cancel, row.remove}) {
            button->setAutoDefault(false);
            layout->addWidget(button, line, 2);
        }
        ++line;

        QObject::connect(row.download, &QPushButton::clicked, this, [this, pack]() {
            m_modelRows.at(pack).error.clear();
            m_models->download(pack);
        });
        QObject::connect(row.cancel, &QPushButton::clicked, m_models,
                         [this, pack]() { m_models->cancelDownload(pack); });
        QObject::connect(row.remove, &QPushButton::clicked, this, [this, pack]() {
            m_modelRows.at(pack).error = m_models->remove(pack);
            updateModelRow(pack);
        });
        updateModelRow(pack);
    }
    layout->addWidget(wrappedLabel(modelLicenceText(), this), line, 0, 1, 3);
    ++line;
    auto* folder = wrappedLabel(m_models->folderText(), this);
    folder->setObjectName(u"modelFolder"_s);
    QObject::connect(folder, &QLabel::linkActivated, m_models, &ModelStore::openFolder);
    layout->addWidget(folder, line, 0, 1, 3);

    QObject::connect(m_models, &ModelStore::packChanged, this, &GenreTaggerSettingsDialog::updateModelRow);
    QObject::connect(m_models, &ModelStore::downloadFinished, this, [this](ModelPack pack, const QString& error) {
        m_modelRows.at(pack).error = error;
        updateModelRow(pack);
    });
    return group;
}

void GenreTaggerSettingsDialog::updateModelRow(ModelPack pack)
{
    const ModelRow& row    = m_modelRows.at(pack);
    const bool downloading = m_models->isDownloading(pack);
    const bool installed   = m_models->isInstalled(pack);

    row.state->setText(!row.error.isEmpty() ? row.error : installed ? tr("Downloaded") : tr("Not downloaded"));
    // Room for a message; the column is only as wide as "Downloaded" otherwise.
    constexpr int ErrorWidth = 220;
    row.state->setMinimumWidth(row.error.isEmpty() ? 0 : ErrorWidth);
    row.state->setToolTip(row.error);
    row.state->setVisible(!downloading);
    row.progress->setVisible(downloading);
    row.progress->setValue(static_cast<int>(m_models->downloadedBytes(pack) * 100 / m_models->info(pack).size()));
    row.download->setVisible(!downloading && !installed);
    row.cancel->setVisible(downloading);
    row.remove->setVisible(!downloading && installed);
}

QGroupBox* GenreTaggerSettingsDialog::createDetectionGroup()
{
    const GenreTaggerSettings settings = GenreTaggerSettings::load();

    auto* group  = new QGroupBox(tr("Detection"), this);
    auto* layout = new QGridLayout(group);
    layout->setColumnStretch(2, 1);

    static constexpr PerField<const char*> Names{QT_TR_NOOP("Genre"), QT_TR_NOOP("Style"), QT_TR_NOOP("Mood")};
    static constexpr PerField<const char*> Hints{
        QT_TR_NOOP("Written to GENRE. Only genres that MusicBrainz lists."),
        QT_TR_NOOP("Written to STYLE. The style names of Discogs, often more specific than the genre."),
        QT_TR_NOOP("Written to MOOD. Moods are subjective: treat them as a suggestion."),
    };
    static constexpr PerField<const char*> ObjectNames{"genre", "style", "mood"};
    int line{0};
    for(const Field field : AllFields) {
        const QString id = QString::fromLatin1(ObjectNames[field]);
        auto* box        = new QCheckBox(tr(Names[field]), this);
        box->setObjectName(id);
        box->setToolTip(tr(Hints[field]));
        box->setChecked(settings.fields[field]);
        auto* limit = new QSpinBox(this);
        limit->setObjectName(id + u"Limit"_s);
        limit->setRange(1, MaximumLimit[field]);
        limit->setValue(settings.limits[field]);
        limit->setPrefix(tr("at most "));
        limit->setEnabled(box->isChecked());
        auto* overwrite = new QCheckBox(tr("Overwrite existing"), this);
        overwrite->setObjectName(id + u"Overwrite"_s);
        overwrite->setToolTip(tr("New values replace the old ones. The table shows both before saving."));
        overwrite->setChecked(settings.overwrite[field]);
        overwrite->setEnabled(box->isChecked());
        QObject::connect(box, &QCheckBox::toggled, limit, &QSpinBox::setEnabled);
        QObject::connect(box, &QCheckBox::toggled, overwrite, &QCheckBox::setEnabled);
        m_fields[field]    = box;
        m_limits[field]    = limit;
        m_overwrite[field] = overwrite;
        layout->addWidget(box, line, 0);
        layout->addWidget(limit, line, 1, Qt::AlignLeft);
        layout->addWidget(overwrite, line, 2, Qt::AlignLeft);
        ++line;
    }

    m_broaderGenres = new QCheckBox(tr("Broader genres (House instead of Deep House)"), this);
    m_broaderGenres->setObjectName(u"broaderGenres"_s);
    m_broaderGenres->setToolTip(tr("Names only the kind of music, such as House, Metal or Jazz, which is right more "
                                   "often. The style keeps the exact name. Used from the next analysis on."));
    m_broaderGenres->setChecked(settings.broaderGenres);
    m_broaderGenres->setEnabled(settings.fields[Field::Genre]);
    QObject::connect(m_fields[Field::Genre], &QCheckBox::toggled, m_broaderGenres, &QCheckBox::setEnabled);
    layout->addWidget(m_broaderGenres, line, 0, 1, 3);
    ++line;

    m_existingTags->setObjectName(u"existingTags"_s);
    const auto addChoice = [this](const QString& text, ExistingTags choice, const QString& hint) {
        m_existingTags->addItem(text, static_cast<int>(choice));
        m_existingTags->setItemData(m_existingTags->count() - 1, hint, Qt::ToolTipRole);
    };
    addChoice(tr("Fill in missing tags"), ExistingTags::FillIn,
              tr("Tags with a value are left alone. Tracks with nothing missing are not analysed."));
    addChoice(tr("Skip tracks that have a genre"), ExistingTags::SkipWithGenre,
              tr("These tracks are not analysed, even if the style or mood is missing. "
                 "Overwriting any tag turns this off."));
    addChoice(tr("Add"), ExistingTags::Add, tr("New values go after the old ones, up to the limits above."));
    m_existingTags->setCurrentIndex(
        std::max(0, m_existingTags->findData(static_cast<int>(settings.existingTags))));
    // Without effect when every tag to fill is overwritten
    const auto updateExistingTags = [this]() {
        m_existingTags->setEnabled(std::ranges::any_of(AllFields, [this](Field field) {
            return m_fields[field]->isChecked() && !m_overwrite[field]->isChecked();
        }));
    };
    updateExistingTags();
    for(const Field field : AllFields) {
        QObject::connect(m_fields[field], &QCheckBox::toggled, this, updateExistingTags);
        QObject::connect(m_overwrite[field], &QCheckBox::toggled, this, updateExistingTags);
    }
    auto* existingRow = new QHBoxLayout;
    existingRow->addWidget(new QLabel(tr("When not overwriting:"), this));
    existingRow->addWidget(m_existingTags, 1);
    layout->addLayout(existingRow, line, 0, 1, 3);
    return group;
}

QGroupBox* GenreTaggerSettingsDialog::createMinimumsGroup()
{
    const GenreTaggerSettings settings = GenreTaggerSettings::load();

    auto* group  = new QGroupBox(tr("Minimum Scores"), this);
    auto* layout = new QGridLayout(group);
    layout->addWidget(wrappedLabel(tr("The models score every result from 0 (does not fit) to 1 (fits). Only results that "
                                      "reach the minimum are used: raise it for fewer but surer tags, lower it for more. "
                                      "Genres and styles score low by nature, so their minimum is low too."),
                                   this),
                      0, 0, 1, 4);

    // Two per row
    int cell{0};
    const auto addMinimum = [this, layout, &cell](const QString& text, const QString& id, float value) {
        auto* box = new QDoubleSpinBox(this);
        box->setObjectName(u"minimum"_s + id);
        box->setDecimals(2);
        box->setSingleStep(0.05);
        box->setRange(LowestMinimum, HighestMinimum);
        box->setValue(value);
        const int row    = 1 + cell / 2;
        const int column = 2 * (cell % 2);
        layout->addWidget(new QLabel(text, this), row, column);
        layout->addWidget(box, row, column + 1, Qt::AlignLeft);
        ++cell;
        return box;
    };
    m_styleMinimum = addMinimum(tr("Genre and style:"), u"Style"_s, settings.styleMinimum);
    for(size_t i{0}; i < BasicMoods.size(); ++i) {
        const QString mood   = QString::fromLatin1(BasicMoods.at(i).name);
        m_moodMinimums.at(i) = addMinimum(tr("Mood %1:").arg(mood), mood, settings.moodMinimums.at(i));
    }

    auto* defaults = new QPushButton(tr("Restore Defaults"), this);
    defaults->setObjectName(u"minimumDefaults"_s);
    defaults->setAutoDefault(false);
    QObject::connect(defaults, &QPushButton::clicked, this, [this]() {
        m_styleMinimum->setValue(StyleMinimum);
        for(size_t i{0}; i < BasicMoods.size(); ++i) {
            m_moodMinimums.at(i)->setValue(BasicMoods.at(i).minimum);
        }
    });
    layout->addWidget(defaults, 1 + (cell + 1) / 2, 0, 1, 4, Qt::AlignRight);
    return group;
}

QGroupBox* GenreTaggerSettingsDialog::createConcurrencyGroup()
{
    const GenreTaggerSettings settings = GenreTaggerSettings::load();

    m_autoConcurrency->setObjectName(u"concurrencyAuto"_s);
    m_concurrencySlider->setObjectName(u"concurrencyCount"_s);
    m_concurrencySlider->setRange(1, maximumThreadCount());
    m_concurrencySlider->setTickPosition(QSlider::TicksBelow);
    m_concurrencySlider->setTickInterval(1);
    m_concurrencySlider->setSingleStep(1);
    m_concurrencySlider->setPageStep(1);
    m_concurrencySlider->setValue(settings.concurrencyCount);
    m_concurrencySlider->setEnabled(!settings.concurrencyAuto);
    m_autoConcurrency->setChecked(settings.concurrencyAuto);

    const auto updateValueLabel = [this]() {
        m_concurrencyValueLabel->setText(u"%1 / %2"_s.arg(m_concurrencySlider->value()).arg(maximumThreadCount()));
    };
    updateValueLabel();
    QObject::connect(m_concurrencySlider, &QSlider::valueChanged, this, updateValueLabel);
    QObject::connect(m_autoConcurrency, &QCheckBox::toggled, m_concurrencySlider, &QSlider::setDisabled);

    auto* sliderRow = new QHBoxLayout;
    sliderRow->addWidget(new QLabel(tr("Threads:"), this));
    sliderRow->addWidget(m_concurrencySlider, 1);
    sliderRow->addWidget(m_concurrencyValueLabel);

    auto* group  = new QGroupBox(tr("Concurrency"), this);
    auto* layout = new QVBoxLayout(group);
    layout->addWidget(m_autoConcurrency);
    layout->addLayout(sliderRow);
    layout->addWidget(wrappedLabel(tr("The threads of the model, which analyses one track at a time."), this));
    return group;
}

void GenreTaggerSettingsDialog::showLicences()
{
    auto* dialog = new QDialog(this);
    dialog->setObjectName(u"licencesDialog"_s);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Licences"));

    QString text = tr("The Genre Tagger contains ONNX Runtime, whose licence and third-party notices follow.");
    for(const auto& name : {u"LICENSE"_s, u"ThirdPartyNotices.txt"_s}) {
        QFile file{u":/genretagger/onnxruntime/"_s + name};
        if(file.open(QIODevice::ReadOnly)) {
            text += u"\n\n"_s + QString::fromUtf8(file.readAll());
        }
    }
    auto* view = new QPlainTextEdit(text, dialog);
    view->setReadOnly(true);
    view->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    auto* layout = new QVBoxLayout(dialog);
    layout->addWidget(view);
    layout->addWidget(buttons);
    dialog->resize(720, 520);
    dialog->open();
}

void GenreTaggerSettingsDialog::accept()
{
    GenreTaggerSettings settings;
    for(const Field field : AllFields) {
        settings.fields[field]    = m_fields[field]->isChecked();
        settings.limits[field]    = m_limits[field]->value();
        settings.overwrite[field] = m_overwrite[field]->isChecked();
    }
    settings.broaderGenres = m_broaderGenres->isChecked();
    settings.styleMinimum  = static_cast<float>(m_styleMinimum->value());
    for(size_t i{0}; i < BasicMoods.size(); ++i) {
        settings.moodMinimums.at(i) = static_cast<float>(m_moodMinimums.at(i)->value());
    }
    settings.existingTags     = static_cast<ExistingTags>(m_existingTags->currentData().toInt());
    settings.concurrencyAuto  = m_autoConcurrency->isChecked();
    settings.concurrencyCount = m_concurrencySlider->value();
    settings.save();

    done(Accepted);
}

} // namespace Fooyin::GenreTagger

#include "moc_genretaggerplugin_settings.cpp"
