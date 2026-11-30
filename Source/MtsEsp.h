#pragma once

#include <memory>

#include <juce_core/juce_core.h>

/// MTS-ESP, where one master plugin in a project tunes every instrument that
/// follows it. The client is ODDSound's, in ThirdParty/MTS-ESP, and talks to a
/// library the user installs with a master. Overtonium connects only when that
/// library is installed, and otherwise plays its own temperament.
namespace ovt::mts {

/// What Overtonium asks of the master. Behind an interface so the tests can
/// stand in for one, since the machines they run on lack a master.
class Connection {
public:
  virtual ~Connection() = default;

  /// Whether the MTS-ESP library is on this computer, so following a master
  /// can do anything. Asked once, as the connection is made.
  virtual bool libraryFound() const = 0;

  /// Whether a master is tuning the project now. Any thread.
  virtual bool hasMaster() const = 0;

  /// The master's frequency for a MIDI key, 0 to 127, in Hz. Any thread, and
  /// only meaningful while hasMaster is true.
  virtual double frequency(int midiNote) const = 0;

  /// The name the master gives its tuning, which may be empty. Message thread.
  virtual juce::String scaleName() const = 0;
};

/// Registers with MTS-ESP for as long as the connection is kept, and
/// deregisters as it goes.
std::unique_ptr<Connection> connect();

/// Where the MTS-ESP library is installed on this kind of computer, as the
/// client looks for it.
juce::File libraryLocation();

} // namespace ovt::mts
