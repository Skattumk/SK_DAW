// SPDX-License-Identifier: AGPL-3.0-only
#include "Project.h"
#include "song/SongFile.h"

#include <cstdio>

namespace ui
{
namespace
{
    constexpr auto recentKey = "recentFiles", recoveryKey = "recoveryOf";
    const char* const missingPrefix = "missing:";

    bool isBuiltIn (const std::string& sound)
    {
        const auto& all = Session::getBuiltInSounds();
        return Session::isSynth (sound) || std::any_of (all.begin(), all.end(), [&] (auto& s) { return s.first == sound; });
    }

    juce::Result writeCopy (const juce::TemporaryFile& temporary, const std::string& text)
    {
        // A file that cannot be opened again is worse than no file.
        if (const auto readBack = song::fromText (text); std::holds_alternative<song::FileError> (readBack))
            return juce::Result::fail (theme::utf8 ("The song was not saved, because it could not be opened again. A plugin may be storing too much data.\n\nDetails: ")
                                        + juce::String (std::get<song::FileError> (readBack).detail));

        {
            juce::FileOutputStream out (temporary.getFile());

            if (! out.openedOk() || ! out.write (text.data(), text.size()))
                return juce::Result::fail (theme::utf8 ("Cannot write to ") + temporary.getFile().getParentDirectory().getFullPathName());

            out.flush();

            if (out.getStatus().failed())
                return juce::Result::fail (theme::utf8 ("Could not write the whole file. Is the disk full?"));
        }

        juce::MemoryBlock data;
        if (! temporary.getFile().loadFileAsData (data) || ! data.matches (text.data(), text.size()))
            return juce::Result::fail (theme::utf8 ("Could not verify the saved file."));

        return juce::Result::ok();
    }

    bool replaceFile (const juce::TemporaryFile& temporary)
    {
       #if JUCE_WINDOWS
        return temporary.overwriteTargetFileWithTemporary();
       #else
        // JUCE can fall back to deleting the destination and copying if rename fails.
        return std::rename (temporary.getFile().getFullPathName().toRawUTF8(), temporary.getTargetFile().getFullPathName().toRawUTF8()) == 0;
       #endif
    }
}

Project::Project (Session& s, juce::PropertiesFile& f, const juce::File& dataFolder)
    : session (s), settings (f), folder (dataFolder), savedSong (s.getSong())
{
    session.addListener (this);
    startTimer (2000);
}

Project::~Project()     { session.removeListener (this); }

bool Project::isModified() const
{
    return session.numPluginTouches != savedTouches || ! (session.getSong() == savedSong);
}

void Project::setClean (const juce::File& f)
{
    numFailures = 0;
    file = f;
    savedSong = session.getSong();
    savedTouches = recoveredTouches = session.numPluginTouches;
    changedSinceRecovery = false;

    if (onChange != nullptr)
        onChange();
}

void Project::startNew()
{
    session.openSong (song::createEmptySong());
    setClean ({});
}

void Project::startDemo()
{
    session.openSong (createDemoSong());
    setClean ({});
}

//==============================================================================
juce::Result Project::read (const juce::File& f, song::Song& result)
{
    if (! f.existsAsFile())
        return juce::Result::fail (theme::utf8 ("The file no longer exists:\n") + f.getFullPathName());

    if (f.getSize() > (juce::int64) song::largestFile)
        return juce::Result::fail (theme::utf8 ("The file is too large to be an SK_DAW project."));

    juce::MemoryBlock data;

    if (! f.loadFileAsData (data))
        return juce::Result::fail (theme::utf8 ("Cannot read ") + f.getFullPathName());

    const auto song = song::fromText (std::string (static_cast<const char*> (data.getData()), data.getSize()));

    if (const auto* error = std::get_if<song::FileError> (&song))
    {
        using Kind = song::FileError::Kind;
        return juce::Result::fail (error->kind == Kind::newer ? theme::utf8 ("This project was made with a newer version of SK_DAW.")
                                    : error->kind == Kind::notASong ? theme::utf8 ("This is not an SK_DAW project.")
                                    : theme::utf8 ("The file is damaged, or is not an SK_DAW project.\n\nDetails: ") + juce::String (error->detail));
    }

    result = std::get<song::Song> (song);
    return juce::Result::ok();
}

bool Project::mayOpenSound (const juce::String& path, const juce::File& projectFolder) const
{
    if (! juce::File::isAbsolutePath (path) || ! Session::isSoundFile (juce::File (path)))
        return false;

    // A project may come from anyone. Opening a file on an unknown server would send the Windows login of the user to it.
    // The server that the project itself was opened from already has it.
    if (path.startsWith ("\\\\") || path.startsWith ("//"))
    {
        if (projectFolder != juce::File() && ! path.contains ("..") && juce::File (path).isAChildOf (projectFolder))
            return true;

        for (auto& own : juce::StringArray::fromLines (settings.getValue ("soundFolders")))
            if (own.isNotEmpty() && juce::File (path).isAChildOf (juce::File (own)))
                return true;

        return false;
    }

    return true;
}

void Project::resolveSounds (song::Song& song, const juce::File& projectFolder) const
{
    song::forEachSound (song, [&] (std::string& sound)
    {
        if (sound.empty() || isBuiltIn (sound))
            return;

        auto path = juce::String::fromUTF8 (sound.c_str());
        path = path.startsWith (missingPrefix) ? path.substring ((int) std::strlen (missingPrefix)) : path;

        // Stored next to the project, where it was, or moved together with the project.
        const auto name = path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
        juce::Array<juce::File> places;

        if (! juce::File::isAbsolutePath (path) && ! path.contains (".."))
            places.add (projectFolder.getChildFile (path));

        if (mayOpenSound (path, projectFolder))
            places.add (juce::File (path));

        if (projectFolder != juce::File() && juce::File::createLegalFileName (name) == name && name.isNotEmpty())
            places.add (projectFolder.getChildFile (name));

        auto found = juce::String (missingPrefix) + path;

        for (auto& place : places)
            if (mayOpenSound (place.getFullPathName(), projectFolder) && place.existsAsFile())
            {
                found = place.getFullPathName();
                break;
            }

        sound = found.toStdString();
    });
}

void Project::makeSoundsRelative (song::Song& song, const juce::File& projectFolder)
{
    // Sounds next to the project stay with it when the folder is moved or shared.
    song::forEachSound (song, [&] (std::string& sound)
    {
        if (const auto path = juce::String::fromUTF8 (sound.c_str()); juce::File::isAbsolutePath (path) && juce::File (path).isAChildOf (projectFolder))
            sound = juce::File (path).getRelativePathFrom (projectFolder).replaceCharacter ('\\', '/').toStdString();
        else if (path.startsWith (missingPrefix))
            sound = path.substring ((int) std::strlen (missingPrefix)).toStdString();
    });
}

juce::Result Project::open (const juce::File& f)
{
    song::Song song;

    if (const auto result = read (f, song); result.failed())
        return result;

    resolveSounds (song, f.getParentDirectory());
    session.openSong (std::move (song));
    setClean (f);
    addRecent (f);
    return juce::Result::ok();
}

juce::Result Project::save (const juce::File& f)
{
    auto song = session.getSongForFile();
    makeSoundsRelative (song, f.getParentDirectory());

    juce::TemporaryFile temporary (f);
    if (const auto result = writeCopy (temporary, song::toText (song)); result.failed())
        return result;

    if (f.existsAsFile())
        backUp (f);

    if (! replaceFile (temporary))
        return juce::Result::fail (theme::utf8 ("Cannot replace ") + f.getFullPathName() + theme::utf8 (". Is it open in another program?"));

    // Not before it is saved: a plugin that remembers too much would make the open song break the rules, and stop every edit.
    session.updatePluginStates();
    setClean (f);
    addRecent (f);
    discardRecovery();
    return juce::Result::ok();
}

/** Backups are named "Beat 2026-12-29 14.05.33.skdaw". */
juce::Array<juce::File> Project::getBackups (const juce::String& name) const
{
    auto files = getBackupFolder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + extension);

    files.removeIf ([&] (const juce::File& f)
    {
        // Not those of "Beat 2" when the name is "Beat".
        const auto all = f.getFileNameWithoutExtension(), date = all.substring (name.length());
        return ! all.startsWith (name + " ") || date.length() < 20 || date[5] != '-' || ! date.containsOnly (" -.()0123456789");
    });

    std::sort (files.begin(), files.end(), [] (auto& a, auto& b) { return a.getFileName() > b.getFileName(); });
    return files;
}

void Project::backUp (const juce::File& f) const
{
    const auto name = f.getFileNameWithoutExtension();
    const auto old = getBackups (name);

    // Saving many times without a change must not push out the versions that differ.
    if (getBackupFolder().createDirectory().failed() || (! old.isEmpty() && old[0].hasIdenticalContentTo (f)))
        return;

    // One that we cannot read may be from a newer version, or be all that is left of a song. It is kept too, but with a name that
    // getBackups() does not count, so that it never pushes out a good one.
    song::Song checked;
    const bool isReadable = read (f, checked).wasOk();

    if (! isReadable)
        for (auto& copy : getBackupFolder().findChildFiles (juce::File::findFiles, false, "*unreadable*" + juce::String (extension)))
            if (copy.hasIdenticalContentTo (f))
                return;

    juce::TemporaryFile backup (getBackupFolder().getNonexistentChildFile (name + juce::Time::getCurrentTime().formatted (" %Y-%m-%d %H.%M.%S") + (isReadable ? "" : " unreadable"), extension));

    if (! f.copyFileTo (backup.getFile()) || ! f.hasIdenticalContentTo (backup.getFile()) || ! replaceFile (backup) || ! isReadable)
        return;

    for (int i = maxBackups - 1; i < old.size(); ++i)
        old[i].deleteFile();
}

juce::File Project::getNextVersion() const
{
    auto name = getName().toStdString();
    juce::File next;

    do
    {
        name = song::makeCopyName (name);
        next = file.getSiblingFile (juce::String::fromUTF8 (name.c_str()) + extension);
    }
    while (next.exists());

    return next;
}

//==============================================================================
std::vector<juce::File> Project::getRecentFiles() const
{
    std::vector<juce::File> files;

    for (auto& path : juce::StringArray::fromLines (settings.getValue (recentKey)))
        if (juce::File::isAbsolutePath (path) && (int) files.size() < maxRecent)
            files.emplace_back (path);

    return files;
}

void Project::addRecent (const juce::File& f)
{
    auto paths = juce::StringArray::fromLines (settings.getValue (recentKey));
    paths.removeString (f.getFullPathName());
    paths.insert (0, f.getFullPathName());
    paths.removeEmptyStrings();
    paths.removeRange (maxRecent, paths.size());
    settings.setValue (recentKey, paths.joinIntoString ("\n"));
}

juce::StringArray Project::getMissing() const
{
    juce::StringArray lines;

    for (auto& p : session.getMissingPlugins())
        lines.add ("Plugin: " + p);

    for (auto& s : session.getMissingSounds())
        lines.add ("Audio file: " + (s.startsWith (missingPrefix) ? s.substring ((int) std::strlen (missingPrefix)) : s));

    return lines;
}

//==============================================================================
void Project::songChanged()
{
    const auto now = juce::Time::getMillisecondCounter();

    if (! std::exchange (changedSinceRecovery, true))
        firstChange = now;

    lastChange = now;

    if (onChange != nullptr)
        onChange();
}

void Project::timerCallback()
{
    // When there is a pause, and at least once a minute. Not in the middle of a drag.
    const auto now = juce::Time::getMillisecondCounter();

    // Some plugins report changes all the time, and asking them all for their state takes a while.
    if (session.numPluginTouches != recoveredTouches && ! changedSinceRecovery && now - lastRecovery > 60000)
        songChanged();

    // After a failure it waits 5 seconds, then 10, and at most a minute. Writing a large song takes time from the window.
    const auto wait = numFailures == 0 ? 0u : juce::jmin (60000u, 2500u << juce::jmin (5, numFailures));

    if (changedSinceRecovery && ! session.isInGesture() && now - lastFailure >= wait && (now - lastChange > 5000 || now - firstChange > 60000))
        writeRecovery();
}

void Project::writeRecovery()
{
    const int touches = session.numPluginTouches;
    if (isModified())
    {
        juce::TemporaryFile temporary (getRecoveryFile());
        if (folder.createDirectory().failed() || writeCopy (temporary, song::toText (session.getSongForFile())).failed() || ! replaceFile (temporary))
        {
            // Again after a pause, even if there is no further edit.
            changedSinceRecovery = true;
            firstChange = lastChange = lastFailure = juce::Time::getMillisecondCounter();
            ++numFailures;
            return;
        }

        settings.setValue (recoveryKey, file.getFullPathName());
        settings.saveIfNeeded();
    }

    changedSinceRecovery = false;
    numFailures = 0;
    recoveredTouches = touches;
    lastRecovery = juce::Time::getMillisecondCounter();
}

std::optional<Project::Recovery> Project::findRecovery() const
{
    const auto f = getRecoveryFile();

    if (! f.existsAsFile())
        return {};

    const auto path = settings.getValue (recoveryKey);
    return Recovery { juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File(), f.getLastModificationTime() };
}

juce::Result Project::recover()
{
    const auto recovery = findRecovery();
    song::Song song;

    if (! recovery)
        return juce::Result::fail (theme::utf8 ("There is no recovery copy."));

    if (const auto result = read (getRecoveryFile(), song); result.failed())
        return result;

    resolveSounds (song, recovery->original.getParentDirectory());
    session.openSong (std::move (song));

    // It differs from what is in the file, so the user is asked to save it.
    setClean (recovery->original);
    savedSong = {};
    songChanged();
    return juce::Result::ok();
}

void Project::setRecoveryAside()
{
    const auto recovery = findRecovery();

    if (! recovery || getBackupFolder().createDirectory().failed())
        return;

    const auto name = recovery->original == juce::File() ? theme::utf8 ("Untitled") : recovery->original.getFileNameWithoutExtension();

    if (getRecoveryFile().moveFileTo (getBackupFolder().getNonexistentChildFile (name + recovery->time.formatted (" %Y-%m-%d %H.%M.%S"), extension)))
        settings.removeValue (recoveryKey);
}

void Project::discardRecovery()
{
    getRecoveryFile().deleteFile();
    settings.removeValue (recoveryKey);
    changedSinceRecovery = false;
}
}
