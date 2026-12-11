#include "DriveLabel.h"

#include <KFilePlacesModel>

#include <Solid/Block>
#include <Solid/Device>
#include <Solid/OpticalDisc>
#include <Solid/OpticalDrive>
#include <Solid/StorageVolume>

#include <QFile>
#include <QHash>
#include <QModelIndex>
#include <QObject>

#include <mntent.h>

namespace DriveLabel {

// Solid reports the kernel's lowercase name, so the common ones are mapped to
// how they are usually written
static QString formatFsType(const QString &fsType)
{
    static const QHash<QString, QString> known = {
        {QStringLiteral("ntfs"), QStringLiteral("NTFS")},
        {QStringLiteral("vfat"), QStringLiteral("FAT32")},
        {QStringLiteral("msdos"), QStringLiteral("FAT16")},
        {QStringLiteral("exfat"), QStringLiteral("exFAT")},
        {QStringLiteral("ext2"), QStringLiteral("ext2")},
        {QStringLiteral("ext3"), QStringLiteral("ext3")},
        {QStringLiteral("ext4"), QStringLiteral("ext4")},
        {QStringLiteral("btrfs"), QStringLiteral("Btrfs")},
        {QStringLiteral("xfs"), QStringLiteral("XFS")},
        {QStringLiteral("f2fs"), QStringLiteral("F2FS")},
        {QStringLiteral("iso9660"), QStringLiteral("CDFS")},
        {QStringLiteral("udf"), QStringLiteral("UDF")},
        {QStringLiteral("swap"), QStringLiteral("Swap")},
        {QStringLiteral("linux_raid_member"), QStringLiteral("RAID")},
        {QStringLiteral("crypto_luks"), QStringLiteral("LUKS")},
    };

    const auto it = known.constFind(fsType.toLower());
    if (it != known.constEnd())
        return it.value();

    // An empty or otherwise unrecognised type is what Explorer calls RAW: a
    // partition with no filesystem the OS can make sense of
    if (fsType.isEmpty())
        return QObject::tr("RAW");
    return fsType.toUpper();
}

QString deviceNode(const KFilePlacesModel *places, const QModelIndex &index)
{
    if (!places || !index.isValid())
        return {};

    // An invalid device yields a null interface, so no type check is needed
    const Solid::Device device = places->deviceForIndex(index);
    const Solid::Block *block = device.as<Solid::Block>();
    if (!block)
        return {};

    // Solid reports the full path, and only the last segment belongs in brackets
    return block->device().section(QLatin1Char('/'), -1);
}

// What Win7 calls an optical drive, from the media the drive can handle
static QString opticalDriveName(const Solid::Device &disc)
{
    Solid::Device device = disc;
    while (device.isValid() && !device.is<Solid::OpticalDrive>())
        device = device.parent();

    const Solid::OpticalDrive *drive = device.as<Solid::OpticalDrive>();
    if (!drive)
        return QObject::tr("CD Drive");

    const Solid::OpticalDrive::MediumTypes media = drive->supportedMedia();
    if (media & (Solid::OpticalDrive::Bd | Solid::OpticalDrive::Bdr | Solid::OpticalDrive::Bdre))
        return QObject::tr("BD-ROM Drive");
    if (media & (Solid::OpticalDrive::Dvdr | Solid::OpticalDrive::Dvdrw | Solid::OpticalDrive::Dvdram
                 | Solid::OpticalDrive::Dvdplusr | Solid::OpticalDrive::Dvdplusrw))
        return QObject::tr("DVD RW Drive");
    if (media & Solid::OpticalDrive::Dvd)
        return QObject::tr("DVD Drive");
    return QObject::tr("CD Drive");
}

QString forPlace(const KFilePlacesModel *places, const QModelIndex &index)
{
    if (!places || !index.isValid())
        return {};

    const QString label = places->text(index);
    const QString node = deviceNode(places, index);
    if (node.isEmpty() || label.isEmpty())
        return label;

    // Win7 names a drive by its volume label, or by its kind when it has none
    // ("Local Disk (C:)"), with the drive letter, which the device node stands
    // in for here; a disc's label follows the letter ("DVD Drive (E:) DVD_ROM")
    const Solid::Device device = places->deviceForIndex(index);
    const Solid::StorageVolume *volume = device.as<Solid::StorageVolume>();
    if (device.is<Solid::OpticalDisc>()) {
        QString name = QStringLiteral("%1 (%2)").arg(opticalDriveName(device), node);
        if (volume && !volume->label().isEmpty())
            name += QLatin1Char(' ') + volume->label();
        return name;
    }
    if (volume && volume->label().isEmpty()) {
        const bool removable =
            places->groupType(index) == KFilePlacesModel::RemovableDevicesType;
        return QStringLiteral("%1 (%2)").arg(
            removable ? QObject::tr("Removable Disk") : QObject::tr("Local Disk"), node);
    }

    // The places model falls back to the node for an unlabelled volume, so a
    // label that already is or carries the node is left alone
    const QString bracketedNode = QLatin1Char('(') + node + QLatin1Char(')');
    if (label == node || label.contains(bracketedNode))
        return label;

    return QStringLiteral("%1 (%2)").arg(label, node);
}

QString fileSystemType(const KFilePlacesModel *places, const QModelIndex &index)
{
    if (!places || !index.isValid())
        return {};

    const Solid::Device device = places->deviceForIndex(index);
    const Solid::StorageVolume *volume = device.as<Solid::StorageVolume>();
    if (!volume)
        return QObject::tr("RAW");

    // Unused/unformatted media has no fsType either, and reads the same as
    // one the kernel failed to recognise
    if (volume->usage() == Solid::StorageVolume::Unused)
        return QObject::tr("RAW");

    return formatFsType(volume->fsType());
}

QList<MountedWindowsDrive> mountedWindowsDrives()
{
    // WSL mounts these volumes outside Solid. The mount table gives their
    // drive letters without querying capacity on the UI thread.
    QList<MountedWindowsDrive> drives;
    FILE *mounts = setmntent("/proc/self/mounts", "r");
    if (!mounts)
        return drives;

    struct mntent entry;
    char buffer[4096];
    while (getmntent_r(mounts, &entry, buffer, sizeof(buffer))) {
        const QByteArray type(entry.mnt_type);
        const QByteArray source(entry.mnt_fsname);
        if ((type != "9p" && type != "drvfs") || source.size() != 3
            || !QChar::fromLatin1(source[0]).isLetter() || !source.endsWith(":\\")) {
            continue;
        }

        const QUrl url = QUrl::fromLocalFile(QFile::decodeName(entry.mnt_dir));
        const QString name = QObject::tr("Windows (%1:)").arg(QChar::fromLatin1(source[0]).toUpper());
        drives.append({url, name});
    }
    endmntent(mounts);
    return drives;
}

} // namespace DriveLabel
