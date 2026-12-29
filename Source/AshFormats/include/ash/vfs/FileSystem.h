// Layered, read-only virtual file system over the original data and remaster archives. Spec: spec/vfs.md.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ash::bsa { class BsaArchive; }

namespace ash::vfs {

enum class LayerKind { Original, Remaster };

// Where a file's bytes are inside its layer: an archive entry's offset and size, or a loose file (offset 0).
struct FileRef {
    uint64_t offset = 0;
    uint64_t size = 0;
    size_t index = 0;  // layer-specific handle
};

class ASH_API Layer {
public:
    virtual ~Layer() = default;
    virtual const std::string& name() const = 0;  // archive or folder path, for messages
    virtual LayerKind kind() const = 0;
    // Looks up a virtual path (already normalised).
    virtual bool find(std::string_view virtualPath, FileRef& out) const = 0;
    virtual bool read(const FileRef& ref, std::vector<uint8_t>& out, std::string& err) const = 0;
    // Every file in the layer, by virtual path.
    virtual void forEach(const std::function<void(const std::string& virtualPath, uint64_t size)>& fn) const = 0;
    // The file on disk, for a loose file ("" for archive entries).
    virtual std::string diskPath(const FileRef&) const { return {}; }
};

// A BSA archive as a layer (spec/bsa.md).
class ASH_API ArchiveLayer final : public Layer {
public:
    ArchiveLayer();
    ~ArchiveLayer() override;
    bool open(const std::string& path, std::string& err);
    const std::string& name() const override;
    LayerKind kind() const override { return LayerKind::Original; }
    bool find(std::string_view virtualPath, FileRef& out) const override;
    bool read(const FileRef& ref, std::vector<uint8_t>& out, std::string& err) const override;
    void forEach(const std::function<void(const std::string&, uint64_t)>& fn) const override;

private:
    std::unique_ptr<ash::bsa::BsaArchive> archive_;
};

// Loose files in the sub-folders of a directory (spec/vfs.md §3: top-level files are not indexed).
class ASH_API DirectoryLayer final : public Layer {
public:
    bool open(const std::string& root, std::string& err, LayerKind kind = LayerKind::Original);
    const std::string& name() const override { return root_; }
    LayerKind kind() const override { return kind_; }
    bool find(std::string_view virtualPath, FileRef& out) const override;
    bool read(const FileRef& ref, std::vector<uint8_t>& out, std::string& err) const override;
    void forEach(const std::function<void(const std::string&, uint64_t)>& fn) const override;
    std::string diskPath(const FileRef& ref) const override;

private:
    struct Entry { std::string virtualPath, diskPath; uint64_t size = 0; };
    std::string root_;
    LayerKind kind_ = LayerKind::Original;
    std::vector<Entry> entries_;
    std::unordered_map<std::string, size_t> index_;
};

struct Hit {
    const Layer* layer = nullptr;
    size_t layerIndex = 0;
    FileRef ref;
};

class ASH_API FileSystem {
public:
    FileSystem() = default;
    FileSystem(const FileSystem&) = delete;
    FileSystem& operator=(const FileSystem&) = delete;
    FileSystem(FileSystem&&) = default;
    FileSystem& operator=(FileSystem&&) = default;

    // spec/vfs.md §2: lower-case ASCII, '\\' → '/', no repeated, leading or "./" slashes.
    static std::string normalize(std::string_view path);

    // Layers added later take priority.
    void addLayer(std::unique_ptr<Layer> layer);
    bool addArchive(const std::string& path, std::string& err);
    bool addDirectory(const std::string& root, std::string& err, LayerKind kind = LayerKind::Original);

    // The original data (spec/vfs.md §3): the archives in load order, then the loose files of dataDir.
    bool openDataFiles(const std::string& dataDir, const std::vector<std::string>& archives, std::string& err);

    // originalOnly skips remaster layers (cache builder, leak gate).
    bool find(std::string_view path, Hit& out, bool originalOnly = false) const;
    bool exists(std::string_view path, bool originalOnly = false) const;
    // A loose file or another archive stands in for one of the game's own, with other contents.
    bool replacedByMod(std::string_view path) const;
    bool read(std::string_view path, std::vector<uint8_t>& out, std::string& err, bool originalOnly = false) const;
    // spec/vfs.md §4. Returns the virtual path ("textures/....dds"), or "" if none exists.
    std::string resolveTexture(std::string_view name, bool originalOnly = false) const;
    // The same for an item's picture (ITEX), below "icons/".
    std::string resolveIcon(std::string_view name, bool originalOnly = false) const;
    // The same for a picture in a book, below "bookart/". One book asks for "theempire" at 377 by 253, which is there
    // as "theempire_377_253" like its sisters: that is tried too.
    std::string resolveBookArt(std::string_view name, int width = 0, int height = 0, bool originalOnly = false) const;

    size_t layerCount() const { return layers_.size(); }
    const Layer& layer(size_t i) const { return *layers_[i]; }

private:
    std::string resolvePicture(const std::string& folder, std::string_view name, bool originalOnly) const;
    std::vector<std::unique_ptr<Layer>> layers_;
};

}  // namespace ash::vfs
