#include "MtsEsp.h"

#include "../ThirdParty/MTS-ESP/libMTSClient.h"

namespace ovt::mts {

namespace {
class Client final : public Connection {
public:
  Client()
      : client(MTS_RegisterClient()), found(libraryLocation().existsAsFile()) {}

  ~Client() override {
    if (client != nullptr)
      MTS_DeregisterClient(client);
  }

  Client(const Client &) = delete;
  Client &operator=(const Client &) = delete;

  bool libraryFound() const override { return found; }

  bool hasMaster() const override {
    return client != nullptr && MTS_HasMaster(client);
  }

  double frequency(int midiNote) const override {
    // Channel -1, since MPE gives every note a channel of its own and the
    // master's table is for the key.
    return client != nullptr
               ? MTS_NoteToFrequency(client,
                                     (char)juce::jlimit(0, 127, midiNote), -1)
               : 0.0;
  }

  juce::String scaleName() const override {
    const auto *name = client != nullptr ? MTS_GetScaleName(client) : nullptr;
    return name != nullptr ? juce::String::fromUTF8(name) : juce::String();
  }

private:
  MTSClient *client = nullptr;
  bool found = false;
};
} // namespace

std::unique_ptr<Connection> connect() { return std::make_unique<Client>(); }

juce::File libraryLocation() {
#if JUCE_WINDOWS
  return juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory)
      .getChildFile("Common Files")
      .getChildFile("MTS-ESP")
      .getChildFile("LIBMTS.dll");
#elif JUCE_MAC
  return juce::File("/Library/Application Support/MTS-ESP/libMTS.dylib");
#else
  return juce::File("/usr/local/lib/libMTS.so");
#endif
}

} // namespace ovt::mts
