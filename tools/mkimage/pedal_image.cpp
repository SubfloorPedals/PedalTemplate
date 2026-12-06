/*
 *  pedal_image.cpp
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-06
 *  Copyright 2026 Thomas Bonk <thomas@meandmymac.de>
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 */

// Host helper of the SD card image builder (tools/mkimage/mkimage.sh). Does
// the parts that need the firmware's own definitions from core/: the layout,
// the MBR, the boot-state record, the default settings document and the
// layout check. mtools formats the partitions and copies the files.

#include <pedal/boot_state.h>
#include <pedal/crc32.h>
#include <pedal/limits.h>
#include <pedal/sd_layout.h>
#include <pedal/settings.h>
#include <pedal/settings_envelope.h>

#include <sys/types.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFailure = 1;
constexpr int kExitUsage = 2;

// Disk signature of every image ("PDLT"); the firmware does not use it.
constexpr std::uint32_t kDiskSignature = 0x544C'4450U;

// Reserved sectors of partitions 2 to 4: the usual FAT32 value.
constexpr std::uint32_t kUsualReservedSectors = 32;

constexpr std::array kPartitions{pedal::Partition::Boot, pedal::Partition::SlotA,
                                 pedal::Partition::SlotB, pedal::Partition::Settings};

constexpr std::string_view kUsage =
    "Usage: pedal_image <command> ...\n"
    "\n"
    "  layout                          print the image size and, per partition:\n"
    "                                  number, first sector, sectors, reserved sectors\n"
    "  mbr <image>                     write the partition table into <image>\n"
    "  boot-state <image> <app.bin>    write the initial boot-state record (slot A\n"
    "                                  active, both slots holding <app.bin>) into both copies\n"
    "  settings <dir> [<effect-json>]  write the default settings document into <dir>\n"
    "  check <image> [<app.bin>]       verify the layout of a freshly built image\n";

// --- files ----------------------------------------------------------------------

struct FileCloser {
    // The unique_ptr below is the owner; fclose only ends its lifetime.
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
    void operator()(std::FILE* file) const { static_cast<void>(std::fclose(file)); }
};
using File = std::unique_ptr<std::FILE, FileCloser>;

File OpenFile(const std::string& path, const char* mode) {
    return File{std::fopen(path.c_str(), mode)};
}

bool ReadAt(std::FILE* file, std::uint64_t offset, std::span<std::uint8_t> bytes) {
    return fseeko(file, static_cast<off_t>(offset), SEEK_SET) == 0 &&
           std::fread(bytes.data(), 1, bytes.size(), file) == bytes.size();
}

bool WriteAt(std::FILE* file, std::uint64_t offset, std::span<const std::uint8_t> bytes) {
    return fseeko(file, static_cast<off_t>(offset), SEEK_SET) == 0 &&
           std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
}

std::uint64_t ByteOffset(std::uint64_t sector) {
    return sector * pedal::kSectorSize;
}

std::uint64_t PartitionByteOffset(pedal::Partition partition, std::uint32_t sector) {
    return ByteOffset(std::uint64_t{pedal::ExpectedExtent(partition).firstSector} + sector);
}

int Fail(std::string_view message) {
    std::cerr << "pedal_image: " << message << '\n';
    return kExitFailure;
}

// The image file of app.bin, after the size limit check.
std::optional<pedal::SlotImage> ReadAppImage(const std::string& path) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error) {
        Fail(path + ": " + error.message());
        return std::nullopt;
    }
    const pedal::ImageCheck check = pedal::CheckImageSize(size, std::nullopt);
    if (check != pedal::ImageCheck::Ok) {
        Fail(path +
             (check == pedal::ImageCheck::Empty ? ": empty" : ": larger than KERNEL_MAX_SIZE"));
        return std::nullopt;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    const File file = OpenFile(path, "rb");
    if (!file || !ReadAt(file.get(), 0, bytes)) {
        Fail(path + ": cannot read");
        return std::nullopt;
    }
    return pedal::SlotImage{.size = static_cast<std::uint32_t>(size),
                            .crc32 = pedal::ComputeCrc32(bytes)};
}

int PartitionNumber(pedal::Partition partition) {
    return static_cast<int>(partition);
}

// --- commands -------------------------------------------------------------------

int Layout() {
    std::cout << "image " << pedal::kImageSectors << '\n';
    for (const pedal::Partition partition : kPartitions) {
        const pedal::PartitionExtent extent = pedal::ExpectedExtent(partition);
        const std::uint32_t reserved = partition == pedal::Partition::Boot
                                           ? pedal::kBootReservedSectors
                                           : kUsualReservedSectors;
        std::cout << PartitionNumber(partition) << ' ' << extent.firstSector << ' '
                  << extent.sectors << ' ' << reserved << '\n';
    }
    return kExitOk;
}

int WriteMbr(const std::string& imagePath) {
    const File image = OpenFile(imagePath, "r+b");
    const pedal::Sector mbr = pedal::EncodeMbr(kDiskSignature);
    if (!image || !WriteAt(image.get(), 0, mbr)) {
        return Fail(imagePath + ": cannot write the MBR");
    }
    return kExitOk;
}

int WriteBootState(const std::string& imagePath, const std::string& appPath) {
    const std::optional<pedal::SlotImage> app = ReadAppImage(appPath);
    if (!app) {
        return kExitFailure;
    }
    const pedal::BootStateRecord record =
        pedal::EncodeBootState(pedal::BuildInitialBootState(*app));
    pedal::Sector sector{};
    std::ranges::copy(record, sector.begin());

    const File image = OpenFile(imagePath, "r+b");
    if (!image) {
        return Fail(imagePath + ": cannot open");
    }
    for (const pedal::PartitionSector copy : {pedal::kBootStateSectorA, pedal::kBootStateSectorB}) {
        if (!WriteAt(image.get(), PartitionByteOffset(pedal::Partition::Boot, copy.value),
                     sector)) {
            return Fail(imagePath + ": cannot write the boot state");
        }
    }
    return kExitOk;
}

int WriteSettings(const std::string& directory, std::optional<std::string_view> effectJson) {
    pedal::SettingsPayload payload;
    if (effectJson) {
        payload.effect = glz::raw_json{std::string{*effectJson}};
    }
    const pedal::SettingsLocation location = pedal::PlanSettingsSave(std::nullopt);
    const auto text = pedal::WriteSettingsDocument(payload, location.generation);
    if (!text) {
        return Fail("cannot serialize the default settings");
    }
    // The firmware must be able to load what the card starts with.
    if (!pedal::ReadSettingsDocument(*text)) {
        return Fail("the default settings do not read back (is the effect JSON valid?)");
    }
    const std::string path =
        (std::filesystem::path{directory} / pedal::SettingsFileName(location.file)).string();
    const File file = OpenFile(path, "wb");
    if (!file || std::fwrite(text->data(), 1, text->size(), file.get()) != text->size()) {
        return Fail(path + ": cannot write");
    }
    return kExitOk;
}

std::string_view Describe(pedal::LayoutError error) {
    switch (error) {
        case pedal::LayoutError::MissingSignature:
            return "no MBR signature";
        case pedal::LayoutError::WrongType:
            return "missing or not FAT32";
        case pedal::LayoutError::WrongStart:
            return "wrong first sector";
        case pedal::LayoutError::WrongSize:
            return "wrong size";
    }
    return "unknown";
}

std::string_view Describe(pedal::VolumeError error) {
    switch (error) {
        case pedal::VolumeError::MissingSignature:
            return "no boot sector signature";
        case pedal::VolumeError::BadSectorSize:
            return "sector size is not 512 bytes";
        case pedal::VolumeError::BadClusterSize:
            return "cluster size is not a power of two";
        case pedal::VolumeError::BadGeometry:
            return "broken file system geometry";
        case pedal::VolumeError::NotFat32:
            return "not FAT32 (too few clusters or FAT16 fields set)";
        case pedal::VolumeError::SizeMismatch:
            return "file system size differs from the partition size";
        case pedal::VolumeError::ReservedTooSmall:
            return "reserved region does not cover the boot-state copies";
    }
    return "unknown";
}

std::string_view Describe(pedal::DecodeError error) {
    switch (error) {
        case pedal::DecodeError::BadMagic:
            return "no boot-state record";
        case pedal::DecodeError::BadFormat:
            return "unknown record format";
        case pedal::DecodeError::BadChecksum:
            return "bad checksum";
        case pedal::DecodeError::BadField:
            return "field out of range";
    }
    return "unknown";
}

// Checks one image and reports every problem it finds.
class ImageChecker {
public:
    ImageChecker(std::string imagePath, std::optional<pedal::SlotImage> app)
        : m_path(std::move(imagePath)), m_app(app) {}

    int Run() {
        m_image = OpenFile(m_path, "rb");
        if (!m_image) {
            return Fail(m_path + ": cannot open");
        }
        CheckSize();
        if (CheckMbr()) {
            for (const pedal::Partition partition : kPartitions) {
                CheckVolume(partition);
            }
            CheckBootState();
        }
        if (m_problems > 0) {
            std::cerr << m_path << ": " << m_problems << " problem(s)\n";
            return kExitFailure;
        }
        std::cout << m_path << ": layout OK\n";
        return kExitOk;
    }

private:
    void Problem(std::string_view message) {
        std::cerr << m_path << ": " << message << '\n';
        ++m_problems;
    }

    void Problem(pedal::Partition partition, std::string_view message) {
        std::cerr << m_path << ": partition " << PartitionNumber(partition) << ": " << message
                  << '\n';
        ++m_problems;
    }

    bool Read(std::uint64_t offset, std::span<std::uint8_t> bytes) {
        if (ReadAt(m_image.get(), offset, bytes)) {
            return true;
        }
        Problem("cannot read at byte " + std::to_string(offset));
        return false;
    }

    void CheckSize() {
        std::error_code error;
        const std::uintmax_t size = std::filesystem::file_size(m_path, error);
        if (error || size < ByteOffset(pedal::kImageSectors)) {
            Problem("shorter than the end of partition 4");
        }
    }

    bool CheckMbr() {
        pedal::Sector mbr{};
        if (!Read(0, mbr)) {
            return false;
        }
        const auto table = pedal::CheckPartitionTable(mbr);
        if (!table) {
            if (table.error().partition) {
                Problem(*table.error().partition, Describe(table.error().error));
            } else {
                Problem(Describe(table.error().error));
            }
            return false;
        }
        return true;
    }

    void CheckVolume(pedal::Partition partition) {
        pedal::Sector bootSector{};
        if (!Read(PartitionByteOffset(partition, 0), bootSector)) {
            return;
        }
        const auto volume = pedal::CheckPartitionVolume(partition, bootSector);
        if (!volume) {
            Problem(partition, Describe(volume.error()));
            return;
        }
        std::cout << "partition " << PartitionNumber(partition) << ": FAT32, "
                  << volume->clusterCount << " clusters of "
                  << volume->sectorsPerCluster * pedal::kSectorSize << " bytes, "
                  << volume->reservedSectors << " reserved sectors\n";
        if (partition == pedal::Partition::Boot) {
            CheckReservedRegion(volume->reservedSectors);
        }
    }

    void CheckReservedRegion(std::uint32_t reservedSectors) {
        std::vector<std::uint8_t> region(static_cast<std::size_t>(ByteOffset(reservedSectors)));
        if (!Read(PartitionByteOffset(pedal::Partition::Boot, 0), region)) {
            return;
        }
        if (const auto foreign = pedal::FindForeignReservedData(region)) {
            Problem(pedal::Partition::Boot,
                    "unexpected data in reserved sector " + std::to_string(foreign->value));
        }
    }

    void CheckBootState() {
        const std::optional<pedal::BootState> expected =
            m_app ? std::optional{pedal::BuildInitialBootState(*m_app)} : std::nullopt;
        for (const pedal::PartitionSector copy :
             {pedal::kBootStateSectorA, pedal::kBootStateSectorB}) {
            pedal::Sector sector{};
            if (!Read(PartitionByteOffset(pedal::Partition::Boot, copy.value), sector)) {
                continue;
            }
            const std::string where = "boot-state copy at sector " + std::to_string(copy.value);
            const pedal::DecodeResult decoded =
                pedal::DecodeBootState(std::span<const std::uint8_t, pedal::kBootStateRecordSize>{
                    sector.data(), pedal::kBootStateRecordSize});
            if (!decoded) {
                Problem(pedal::Partition::Boot,
                        where + ": " + std::string{Describe(decoded.error())});
            } else if (expected && *decoded != *expected) {
                Problem(pedal::Partition::Boot, where + ": does not match app.bin");
            }
        }
    }

    std::string m_path;
    std::optional<pedal::SlotImage> m_app;
    File m_image;
    int m_problems = 0;
};

int Check(const std::string& imagePath, std::optional<std::string> appPath) {
    std::optional<pedal::SlotImage> app;
    if (appPath) {
        app = ReadAppImage(*appPath);
        if (!app) {
            return kExitFailure;
        }
    }
    return ImageChecker{imagePath, app}.Run();
}

int Usage() {
    std::cerr << kUsage;
    return kExitUsage;
}

}  // namespace

int main(int argc, char* argv[]) {
    const std::span<char*> arguments{argv, static_cast<std::size_t>(argc)};
    const std::vector<std::string> args(arguments.begin() + 1, arguments.end());
    if (args.empty()) {
        return Usage();
    }
    const std::string_view command = args.front();
    const std::size_t operands = args.size() - 1;
    if (command == "layout" && operands == 0) {
        return Layout();
    }
    if (command == "mbr" && operands == 1) {
        return WriteMbr(args.at(1));
    }
    if (command == "boot-state" && operands == 2) {
        return WriteBootState(args.at(1), args.at(2));
    }
    if (command == "settings" && (operands == 1 || operands == 2)) {
        return WriteSettings(
            args.at(1), operands == 2 ? std::optional<std::string_view>{args.at(2)} : std::nullopt);
    }
    if (command == "check" && (operands == 1 || operands == 2)) {
        return Check(args.at(1), operands == 2 ? std::optional{args.at(2)} : std::nullopt);
    }
    return Usage();
}
