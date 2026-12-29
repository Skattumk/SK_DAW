// SPDX-License-Identifier: AGPL-3.0-only
#include "Project.h"
#include "song/SongFile.h"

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

    juce::Result writeSafely (const juce::File& target, const std::string& text)
    {
        juce::TemporaryFile temporary (target);

        {
            juce::FileOutputStream out (temporary.getFile());

            if (! out.openedOk() || ! out.write (text.data(), text.size()))
                return juce::Result::fail (theme::utf8 ("Kan ikke skrive til ") + target.getParentDirectory().getFullPathName());

            out.flush();

            if (out.getStatus().failed())
                return juce::Result::fail (theme::utf8 ("Kunne ikke skrive hele filen. Er disken full?"));
        }

        return temporary.overwriteTargetFileWithTemporary() ? juce::Result::ok()
                                                            : juce::Result::fail (theme::utf8 ("Kan ikke erstatte ") + target.getFullPathName()
                                                                                   + theme::utf8 (". Er den åpen i et annet program?"));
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
    return session.pluginWasTouched || ! (session.getSong() == savedSong);
}

void Project::setClean (const juce::File& f)
{
    file = f;
    savedSong = session.getSong();
    session.pluginWasTouched = false;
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
        return juce::Result::fail (theme::utf8 ("Filen finnes ikke lenger:\n") + f.getFullPathName());

    if (f.getSize() > (juce::int64) song::largestFile)
        return juce::Result::fail (theme::utf8 ("Filen er for stor til å være et SK_DAW-prosjekt."));

    juce::MemoryBlock data;

    if (! f.loadFileAsData (data))
        return juce::Result::fail (theme::utf8 ("Kan ikke lese ") + f.getFullPathName());

    const auto song = song::fromText (std::string (static_cast<const char*> (data.getData()), data.getSize()));

    if (const auto* error = std::get_if<song::FileError> (&song))
    {
        using Kind = song::FileError::Kind;
        return juce::Result::fail (error->kind == Kind::newer ? theme::utf8 ("Prosjektet er laget med en nyere versjon av SK_DAW.")
                                    : error->kind == Kind::notASong ? theme::utf8 ("Dette er ikke et SK_DAW-prosjekt.")
                                    : theme::utf8 ("Filen er ødelagt, eller er ikke et SK_DAW-prosjekt.\n\nDetaljer: ") + juce::String (error->detail));
    }

    result = std::get<song::Song> (song);
    return juce::Result::ok();
}

bool Project::mayOpenSound (const juce::String& path) const
{
    // A project may come from anyone. Opening a file on an unknown server would send the Windows login of the user to it.
    if (path.startsWith ("\\\\") || path.startsWith ("//"))
    {
        for (auto& own : juce::StringArray::fromLines (settings.getValue ("soundFolders")))
            if (own.isNotEmpty() && juce::File (path).isAChildOf (juce::File (own)))
                return true;

        return false;
    }

    return juce::File::isAbsolutePath (path) && juce::File (path).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
}

void Project::resolveSounds (song::Song& song, const juce::File& projectFolder) const
{
    for (auto& c : song.channels)
    {
        if (c.sound.empty() || isBuiltIn (c.sound))
            continue;

        auto path = juce::String::fromUTF8 (c.sound.c_str());
        path = path.startsWith (missingPrefix) ? path.substring ((int) std::strlen (missingPrefix)) : path;

        // Stored next to the project, where it was, or moved together with the project.
        const auto name = path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
        juce::Array<juce::File> places;

        if (! juce::File::isAbsolutePath (path) && ! path.contains (".."))
            places.add (projectFolder.getChildFile (path));

        if (mayOpenSound (path))
            places.add (juce::File (path));

        if (projectFolder != juce::File() && juce::File::createLegalFileName (name) == name && name.isNotEmpty())
            places.add (projectFolder.getChildFile (name));

        auto found = juce::String (missingPrefix) + path;

        for (auto& place : places)
            if (mayOpenSound (place.getFullPathName()) && place.existsAsFile())
            {
                found = place.getFullPathName();
                break;
            }

        c.sound = found.toStdString();
    }
}

void Project::makeSoundsRelative (song::Song& song, const juce::File& projectFolder)
{
    // Sounds next to the project stay with it when the folder is moved or shared.
    for (auto& c : song.channels)
        if (const auto path = juce::String::fromUTF8 (c.sound.c_str()); juce::File::isAbsolutePath (path) && juce::File (path).isAChildOf (projectFolder))
            c.sound = juce::File (path).getRelativePathFrom (projectFolder).replaceCharacter ('\\', '/').toStdString();
        else if (path.startsWith (missingPrefix))
            c.sound = path.substring ((int) std::strlen (missingPrefix)).toStdString();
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
    session.updatePluginStates();
    auto song = session.getSong();
    makeSoundsRelative (song, f.getParentDirectory());

    if (f.existsAsFile())
        backUp (f);

    if (const auto result = writeSafely (f, song::toText (song)); result.failed())
        return result;

    setClean (f);
    addRecent (f);
    discardRecovery();
    return juce::Result::ok();
}

void Project::backUp (const juce::File& f) const
{
    const auto target = getBackupFolder();

    if (target.createDirectory().failed())
        return;

    f.copyFileTo (target.getNonexistentChildFile (f.getFileNameWithoutExtension() + juce::Time::getCurrentTime().formatted (" %Y-%m-%d %H.%M.%S"), extension));

    auto all = target.findChildFiles (juce::File::findFiles, false, juce::String ("*") + extension);
    std::sort (all.begin(), all.end(), [] (auto& a, auto& b) { return a.getCreationTime() > b.getCreationTime(); });

    for (int i = maxBackups; i < all.size(); ++i)
        all[i].deleteFile();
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
        lines.add ("Lyd: " + (s.startsWith (missingPrefix) ? s.substring ((int) std::strlen (missingPrefix)) : s));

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
    if (session.pluginWasTouched && ! changedSinceRecovery)
        songChanged();

    // When there is a pause, and at least once a minute. Not in the middle of a drag.
    const auto now = juce::Time::getMillisecondCounter();

    if (changedSinceRecovery && ! session.isInGesture() && (now - lastChange > 5000 || now - firstChange > 60000))
        writeRecovery();
}

void Project::writeRecovery()
{
    changedSinceRecovery = false;

    if (! isModified())
        return;

    if (folder.createDirectory().wasOk() && writeSafely (getRecoveryFile(), song::toText (session.getSongForFile())).wasOk())
    {
        settings.setValue (recoveryKey, file.getFullPathName());
        settings.saveIfNeeded();
    }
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
        return juce::Result::fail (theme::utf8 ("Det finnes ingen kopi å hente."));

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

void Project::discardRecovery()
{
    getRecoveryFile().deleteFile();
    settings.removeValue (recoveryKey);
    changedSinceRecovery = false;
}
}
