#include "FileClipboard.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <shlobj.h>
 #include <cstring>

// The CF_HDROP format: a DROPFILES header followed by the path and two terminating zeros.
bool copyFileToClipboard (const juce::File& file)
{
    const auto path = file.getFullPathName();
    const auto* wide = path.toWideCharPointer();
    const size_t chars = std::wcslen (wide);
    const size_t bytes = sizeof (DROPFILES) + (chars + 2) * sizeof (wchar_t);

    HGLOBAL memory = GlobalAlloc (GHND, bytes);   // zeroed, so the terminating zeros are in place

    if (memory == nullptr)
        return false;

    auto* drop = static_cast<DROPFILES*> (GlobalLock (memory));
    drop->pFiles = sizeof (DROPFILES);
    drop->fWide = TRUE;
    std::memcpy (reinterpret_cast<char*> (drop) + sizeof (DROPFILES), wide, chars * sizeof (wchar_t));
    GlobalUnlock (memory);

    if (! OpenClipboard (nullptr))
    {
        GlobalFree (memory);
        return false;
    }

    EmptyClipboard();
    const bool set = SetClipboardData (CF_HDROP, memory) != nullptr;
    CloseClipboard();

    if (! set)
        GlobalFree (memory);

    return set;
}
#else
bool copyFileToClipboard (const juce::File&)
{
    return false;
}
#endif
