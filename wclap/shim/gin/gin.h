// Stands in for gin's FileSystemWatcher (https://github.com/FigBug/Gin), the only part of gin the editor uses. It reloads the
// colours and positions while the author changes them, in debug builds only. Nothing changes them here.
#pragma once

#include <juce_core/juce_core.h>

namespace gin
{
struct FileSystemWatcher
{
    enum FileSystemEvent
    {
        fileCreated,
        fileDeleted,
        fileUpdated,
        fileRenamedOldName,
        fileRenamedNewName
    };

    struct Listener
    {
        virtual ~Listener() = default;
        virtual void fileChanged (const juce::File&, FileSystemEvent) {}
    };

    void addFolder (const juce::File&) {}
    void addListener (Listener*) {}
    void removeListener (Listener*) {}
};
} // namespace gin
