#pragma once
#include <keke_module/module.hpp>

namespace keke
{
class Editor;
class EditorExtension : public Module
{
public:
    virtual void Configure(Editor&) {}
};

class EditorExtensions
{
public:
    ModuleFactory Bind(std::unique_ptr<EditorExtension> (*factory)())
    {
        return [this, factory]
        {
            auto extension = factory();
            extensions_.push_back(extension.get());
            return extension;
        };
    }
    void Configure(Editor& editor) const
    {
        for (auto* extension : extensions_) extension->Configure(editor);
    }

private:
    std::vector<EditorExtension*> extensions_;
};

int RunEditorProject(
    int argc,
    char** argv,
    std::string_view slug,
    std::string_view manifest,
    std::string_view target,
    Composition (*project)(EditorExtensions&));
}  // namespace keke
