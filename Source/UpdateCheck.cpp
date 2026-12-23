#include "UpdateCheck.h"

// For MessageManager::callAsync. Kept out of the header so it stays on
// juce_core alone.
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

namespace ovt {

namespace {
/// Splits a dotted version into its numbers. An empty result marks a string
/// that fails to parse as a version.
juce::Array<int> parts(const juce::String &raw) {
  juce::Array<int> out;
  auto text = raw.trim();

  if (text.startsWithIgnoreCase("v"))
    text = text.substring(1);

  for (const auto &piece : juce::StringArray::fromTokens(text, ".", "")) {
    if (piece.isEmpty() || !piece.containsOnly("0123456789"))
      return {};

    out.add(piece.getIntValue());
  }

  return out;
}
} // namespace

bool isNewerVersion(const juce::String &candidate,
                    const juce::String &current) {
  const auto a = parts(candidate);
  const auto b = parts(current);

  if (a.isEmpty() || b.isEmpty())
    return false;

  for (int i = 0; i < juce::jmax(a.size(), b.size()); ++i) {
    // A missing component is zero.
    const int x = i < a.size() ? a[i] : 0;
    const int y = i < b.size() ? b[i] : 0;

    if (x != y)
      return x > y;
  }

  return false;
}

std::optional<ReleaseInfo> parseReleaseJson(const juce::String &json) {
  const auto parsed = juce::JSON::parse(json);

  if (!parsed.isObject())
    return std::nullopt;

  ReleaseInfo info;
  info.version = parsed.getProperty("version", {}).toString().trim();
  info.url = parsed.getProperty("url", {}).toString().trim();

  if (info.version.isEmpty())
    return std::nullopt;

  // The link is opened in a browser, so it may only lead to this project's
  // pages on GitHub, and a ".." could climb out of them. Any other link, or a
  // missing one, falls back to the releases page.
  if (!info.url.startsWith(kReleasePages) || info.url.contains(".."))
    info.url = kLatestRelease;

  return info;
}

namespace {
/// Where the settings file is. Callers open the file themselves.
///
/// Each caller builds a PropertiesFile, uses it and lets it go. A
/// PropertiesFile is a juce::Timer, and holding one in a static deadlocks the
/// host when the binary unloads. A plugin keeps all its state in its instances,
/// since the host destroys statics when it unloads the binary, which can be
/// long after the last instance goes.
juce::PropertiesFile::Options settingsOptions() {
  juce::PropertiesFile::Options o;
  o.applicationName = "Overtonium";
  o.folderName = "Dehli Musikk/Overtonium";
  o.filenameSuffix = "settings";
  o.osxLibrarySubFolder = "Application Support";
  return o;
}

const char *const kAllowed = "updateCheckAllowed";
const char *const kOffered = "updateCheckOffered";
const char *const kAnnounced = "announcedVersion";

/// Reads one flag, with the file open only for that read.
bool flag(const char *key) {
  juce::PropertiesFile file(settingsOptions());
  return file.getBoolValue(key, false);
}

/// Writes one flag and puts it on disk before returning.
void setFlag(const char *key, bool value) {
  juce::PropertiesFile file(settingsOptions());
  file.setValue(key, value);
  file.saveIfNeeded();
}
} // namespace

bool updateCheckAllowed() { return flag(kAllowed); }

void setUpdateCheckAllowed(bool allowed) { setFlag(kAllowed, allowed); }

bool updateCheckOffered() { return flag(kOffered); }

void markUpdateCheckOffered() { setFlag(kOffered, true); }

void setUpdateCheckOffered(bool offered) { setFlag(kOffered, offered); }

juce::String announcedVersion() {
  juce::PropertiesFile file(settingsOptions());
  return file.getValue(kAnnounced);
}

void markVersionAnnounced(const juce::String &version) {
  juce::PropertiesFile file(settingsOptions());
  file.setValue(kAnnounced, version);
  file.saveIfNeeded();
}

UpdateCheck::UpdateCheck() : UpdateCheck(kFeedUrl) {}

UpdateCheck::UpdateCheck(const juce::String &feed)
    : juce::Thread("Overtonium update check"), feedUrl(feed) {}

UpdateCheck::~UpdateCheck() {
  // cancel closes a connection still being made, so the thread ends within
  // moments. The wait must still outlast the fetch's five second timeout. If
  // it expires, stopThread kills the thread, which can leave allocator or
  // socket locks held and hang the message thread.
  cancel();
  stopThread(10000);
}

void UpdateCheck::cancel() {
  const juce::ScopedLock sl(lock);
  cancelled = true;
  again = false;

  if (open != nullptr)
    open->cancel();
}

bool UpdateCheck::cancelledNow() const {
  const juce::ScopedLock sl(lock);
  return cancelled || threadShouldExit();
}

void UpdateCheck::setListener(std::function<void()> fn) {
  const juce::ScopedLock sl(lock);
  listener = std::move(fn);
}

void UpdateCheck::start(const juce::String &currentVersion) {
  {
    const juce::ScopedLock sl(lock);
    current = currentVersion;

    // A fetch running carries on. One that was cancelled is followed by
    // another.
    if (busy) {
      again = again || cancelled;
      cancelled = false;
      return;
    }

    busy = true;
    cancelled = false;
  }

  // The last run has returned, but its thread can take a moment longer to
  // end, and starting it again before then would do nothing.
  waitForThreadToExit(1000);
  startThread(juce::Thread::Priority::background);
}

std::optional<ReleaseInfo> UpdateCheck::newerRelease() const {
  const juce::ScopedLock sl(lock);
  return found;
}

void UpdateCheck::run() {
  for (;;) {
    fetch();

    const juce::ScopedLock sl(lock);

    if (!again || threadShouldExit()) {
      busy = false;
      again = false;
      return;
    }

    again = false;
  }
}

void UpdateCheck::fetch() {
  juce::WebInputStream stream(juce::URL(feedUrl), false);
  stream.withConnectionTimeout(5000).withNumRedirectsToFollow(3);

  {
    const juce::ScopedLock sl(lock);

    if (cancelled)
      return;

    open = &stream;
  }

  // Let go of before the stream goes, whatever way this returns.
  const juce::ScopeGuard forget{[this] {
    const juce::ScopedLock sl(lock);
    open = nullptr;
  }};

  if (!stream.connect(nullptr) || cancelledNow())
    return;

  // Read in pieces, so the memory held is bounded and cancel() takes effect
  // within one chunk.
  juce::MemoryOutputStream body;

  while (body.getDataSize() < kMaxFeedBytes) {
    if (cancelledNow())
      return;

    char chunk[1024];
    const auto got = stream.read(chunk, static_cast<int>(sizeof(chunk)));

    if (got <= 0)
      break;

    body.write(chunk, static_cast<size_t>(got));
  }

  if (cancelledNow())
    return;

  juce::String version;

  {
    const juce::ScopedLock sl(lock);
    version = current;
  }

  const auto info = parseReleaseJson(body.toString());

  if (!info.has_value() || !isNewerVersion(info->version, version))
    return;

  // Taken under the lock, since the message thread may replace it while this
  // runs. The window that set it can close before this thread is joined, so
  // the listener may be called after the window has gone, and has to check.
  std::function<void()> callback;

  {
    const juce::ScopedLock sl(lock);
    found = info;
    callback = listener;
  }

  if (callback != nullptr)
    juce::MessageManager::callAsync([callback] { callback(); });
}

} // namespace ovt
