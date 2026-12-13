#include "PreviewPane.h"
#include "FolderIcons.h"
#include "Win7Format.h"
#include "aero/text.h"
#include "aero/artwork.h"

#include <KIO/Global>
#include <KIO/PreviewJob>

#include <KIO/TransferJob>
#include <QFontDatabase>
#include <QPlainTextEdit>
#include <QLabel>
#include <QPixmap>
#include <QVBoxLayout>

namespace {

// Windows renders into roughly a 256px box
constexpr int kPaneWidth = 250;
constexpr int kPreviewSize = 220;

} // namespace

PreviewPane::PreviewPane(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("win7PreviewPane"));
    setStyleSheet(Aero::panelSheet(objectName(), Aero::Palette::Surface,
                                   Qt::LeftEdge, Aero::Palette::PaneRule));
    setMinimumWidth(160);
    resize(kPaneWidth, height());

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 16, 12, 12);
    root->setSpacing(10);

    m_image = new QLabel;
    m_image->setAlignment(Qt::AlignCenter);
    m_image->setMinimumHeight(kPreviewSize);
    m_image->setStyleSheet("background: transparent;");
    root->addWidget(m_image, 0, Qt::AlignHCenter);

    m_name = Aero::label(QString(), 9, Aero::Palette::SoftText);
    m_name->setTextFormat(Qt::PlainText);
    m_name->setWordWrap(true);
    m_name->setAlignment(Qt::AlignHCenter);
    root->addWidget(m_name);

    m_detail = Aero::label(QString(), 9, Aero::Palette::MutedText);
    m_detail->setWordWrap(true);
    m_detail->setAlignment(Qt::AlignHCenter);
    root->addWidget(m_detail);

    m_text = new QPlainTextEdit;
    m_text->setReadOnly(true);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_text->setAccessibleName(tr("Text preview"));
    m_text->hide();
    root->addWidget(m_text, 1);
    root->setAlignment(Qt::AlignTop);
    showPlaceholder(tr("Select a file to preview."));
}

PreviewPane::~PreviewPane()
{
    cancelPreview();
}

void PreviewPane::cancelPreview()
{
    if (m_job)
        m_job->kill();
    m_job = nullptr;
    m_text->hide();
    m_text->clear();
    m_image->show();
}

void PreviewPane::showPlaceholder(const QString &text)
{
    m_image->setPixmap(QPixmap());
    m_name->setText(text);
    m_detail->clear();
}

void PreviewPane::setItems(const QList<KFileItem> &items)
{
    cancelPreview();

    if (items.isEmpty()) {
        m_pending.clear();
        showPlaceholder(tr("Select a file to preview."));
        return;
    }
    if (items.size() > 1) {
        m_pending.clear();
        showPlaceholder(tr("%1 items selected.").arg(items.size()));
        return;
    }

    const KFileItem &item = items.first();
    m_pending = item.url();

    QString detail = item.isDir() ? tr("File folder") : item.mimeComment();
    if (!item.isDir())
        detail = QStringLiteral("%1  •  %2").arg(detail,
                                                 Win7Format::byteSize(item.size()));
    m_name->setText(item.text());
    m_detail->setText(detail);

    // Up immediately so the pane is never blank while the preview renders
    m_image->setPixmap(FolderIcons::forItem(item).pixmap(64, 64));

    // Stream a bounded prefix. Never render markup or fetch remote text.
    if (item.isRegularFile() && m_pending.isLocalFile()
        && item.determineMimeType().inherits(QStringLiteral("text/plain"))) {
        constexpr qsizetype limit = 64 * 1024;
        auto *reader = KIO::get(m_pending, KIO::NoReload, KIO::HideProgressInfo);
        m_job = reader;
        connect(reader, &KIO::TransferJob::data, this,
                [this, reader, bytes = QByteArray(), detail](KIO::Job *, const QByteArray &chunk) mutable {
            if (m_job != reader)
                return;
            bytes.append(chunk.constData(), qMin(chunk.size(), qsizetype(limit - bytes.size())));
            if (!chunk.isEmpty() && bytes.size() < limit)
                return;
            if (!chunk.isEmpty())
                reader->kill();
            if (bytes.contains(char(0)))
                return;
            if (bytes.size() == limit)
                m_detail->setText(detail + tr("  •  First 64 KiB"));
            m_image->hide();
            m_text->setPlainText(QString::fromUtf8(bytes));
            m_text->show();
        });
        return;
    }

    const QSize previewSize(kPreviewSize, kPreviewSize);
    auto *job = new KIO::PreviewJob(KFileItemList({item}), previewSize);
    m_job = job;
    job->setIgnoreMaximumSize(false);
    job->setScaleType(KIO::PreviewJob::ScaledAndCached);

    connect(job, &KIO::PreviewJob::gotPreview, this,
            [this](const KFileItem &previewed, const QPixmap &pixmap) {
        // Or a slow preview draws the previous file over the current one
        if (previewed.url() == m_pending)
            m_image->setPixmap(pixmap);
    });
    // Failure needs no handler, the icon above already being the fallback
    job->start();
}
