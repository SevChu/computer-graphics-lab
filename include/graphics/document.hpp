#pragma once
#include "graphics/scene.hpp"
#include <filesystem>
#include <string>

namespace graphics {
struct DocumentContent {
    SceneState scene;
    StrokeStyle stroke{};
    FillStyle fill{false, {180,210,250}};
};
// Versioned editable document. Locale independent, finite values only, bounded input.
std::string encodeDocument(const DocumentContent& content);
DocumentContent decodeDocument(const std::string& text);

// History stores source geometry, never full canvas/raster caches.
class Document {
public:
    Document(int width, int height);
    Scene& scene() { return scene_; }
    StrokeStyle& stroke() { return stroke_; }
    FillStyle& fill() { return fill_; }
    const StrokeStyle& stroke() const { return stroke_; }
    const FillStyle& fill() const { return fill_; }
    void commit(const std::string& label);
    bool undo();
    bool redo();
    bool canUndo() const { return cursor_ > 0; }
    bool canRedo() const { return cursor_ + 1 < history_.size(); }
    std::string undoLabel() const;
    std::string redoLabel() const;
    bool dirty() const { return history_[cursor_].id != savedId_; }
    const std::string& path() const { return path_; }
    void newDocument();
    void open(const std::string& path);
    void save(const std::string& path);
    // Change a single property, preserving the others for mixed selections.
    void setStrokeColor(Color color, bool selected);
    void setFillColor(Color color, bool selected);
    void setWidth(int width, bool selected);
    void setLineStyle(LineStyle style, bool selected);
    void transformObjects(const std::vector<ObjectId>& ids, const Affine2D& operation,
                          const std::string& label = {});
private:
    struct Entry { DocumentContent content; std::string label; std::uint64_t id; std::size_t bytes; };
    DocumentContent content() const;
    void reset(DocumentContent content, std::string path);
    void restore(std::size_t cursor);
    void changeStyle(const std::optional<Color>& strokeColor, const std::optional<Color>& fillColor,
                     const std::optional<int>& width, const std::optional<LineStyle>& style, bool selected);
    Scene scene_;
    StrokeStyle stroke_{};
    FillStyle fill_{false,{180,210,250}};
    std::vector<Entry> history_;
    std::size_t cursor_ = 0;
    std::uint64_t nextId_ = 1, savedId_ = 0, sceneRevision_ = 0;
    std::string path_;
};
} // namespace graphics
