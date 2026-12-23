#pragma once

#include <functional>
#include <optional>

#include <juce_core/juce_core.h>

namespace ovt {

/// Whether `candidate` names a release later than `current`.
///
/// Both are dotted numbers, with an optional leading v. Missing components
/// count as zero. When either string fails to parse, the answer is false.
bool isNewerVersion(const juce::String &candidate, const juce::String &current);

/// Whether the update check may run, and whether the offer to turn it on
/// has been made.
///
/// Kept machine-wide in a settings file beside the presets, apart from the
/// plugin state, so a new instance finds the answer already given.
bool updateCheckAllowed();
void setUpdateCheckAllowed(bool);

bool updateCheckOffered();
void markUpdateCheckOffered();

/// Clears the mark as well as setting it, so a test can restore the answer.
void setUpdateCheckOffered(bool);

/// The newest release already announced, so each is announced once. Empty
/// until the first is. Kept in the same settings file.
juce::String announcedVersion();
void markVersionAnnounced(const juce::String &version);

/// The one release the plugin asks about.
struct ReleaseInfo {
  juce::String version;
  juce::String url;
};

/// Where a release's link may lead, and the page it goes to otherwise.
inline constexpr const char *kReleasePages =
    "https://github.com/benjamindehli/overtonium/";
inline constexpr const char *kLatestRelease =
    "https://github.com/benjamindehli/overtonium/releases/latest";

/// Reads a release description out of the JSON the site publishes.
/// Returns an empty result for anything unexpected. A link outside
/// kReleasePages is replaced by kLatestRelease.
std::optional<ReleaseInfo> parseReleaseJson(const juce::String &json);

/// Asks the project page whether there is a newer release.
///
/// The check runs and opens a socket only once `start` is called, which the
/// editor does only when the setting allows it. The request runs on its own
/// thread.
class UpdateCheck final : private juce::Thread {
public:
  UpdateCheck();

  /// Reads @p feed in place of kFeedUrl, for the tests.
  explicit UpdateCheck(const juce::String &feed);
  ~UpdateCheck() override;

  /// Fetches in the background. A fetch already running carries on, and one
  /// that was cancelled is followed by a new one, so a window opened while the
  /// last one's fetch ends still gets an answer. The listener is called on the
  /// message thread only if a newer release is found.
  void start(const juce::String &currentVersion);

  /// Asks the fetch to give up and returns at once. A connection still being
  /// made is closed, so the thread ends within moments.
  ///
  /// For an editor closing: waiting on the message thread for a silent socket
  /// would hang the window. The owner joins the thread later.
  void cancel();

  /// The newer release, if the last check found one.
  std::optional<ReleaseInfo> newerRelease() const;

  /// Called on the message thread when a newer release is found.
  ///
  /// Guarded by the same lock as the result. Whatever it captures must survive
  /// being called after the editor that set it has gone.
  void setListener(std::function<void()>);

  /// Where the answer comes from: a static file the release workflow writes
  /// beside the documentation.
  static constexpr const char *kFeedUrl =
      "https://benjamindehli.github.io/overtonium/latest.json";

  /// The most of that file the plugin will read.
  static constexpr size_t kMaxFeedBytes = 4096;

private:
  void run() override;

  /// One fetch, given up as soon as it is cancelled.
  void fetch();

  bool cancelledNow() const;

  mutable juce::CriticalSection lock;

  const juce::String feedUrl;

  // Guarded by lock.
  juce::String current;
  std::optional<ReleaseInfo> found;
  std::function<void()> listener;

  /// Whether run is fetching, whether start asked for another fetch after it,
  /// and whether the fetch has been told to give up.
  bool busy = false;
  bool again = false;
  bool cancelled = false;

  /// The connection being made or read, for cancel to close.
  juce::WebInputStream *open = nullptr;
};

} // namespace ovt
