// Copyright 2026 The zelium Authors
// Use, redistribution and modification are governed by the GPL-3.0 license.

#include "chrome/browser/net/zelium_profile_network.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "base/supports_user_data.h"
#include "build/config/linux/dbus/buildflags.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/zelium_profile_policy.h"
#include "chrome/grit/zelium_strings.h"
#include "mojo/public/cpp/bindings/remote_set.h"
#include "net/base/ip_endpoint.h"
#include "net/base/net_errors.h"
#include "net/base/network_change_notifier.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "ui/base/l10n/l10n_util.h"

#if BUILDFLAG(USE_DBUS)
#include "base/values.h"
#include "components/dbus/thread_linux/dbus_thread_linux.h"
#include "dbus/bus.h"
#include "dbus/message.h"
#include "dbus/object_proxy.h"
#include "dbus/values_util.h"
#endif

namespace zelium {
namespace {

using Servers = std::vector<net::IPEndPoint>;

#if BUILDFLAG(USE_DBUS)
constexpr char kDnsManager[] = "org.freedesktop.NetworkManager.DnsManager";
constexpr char kProperties[] = "org.freedesktop.DBus.Properties";

dbus::ObjectProxy* DnsProxy() {
  auto bus = dbus_thread_linux::GetSharedSystemBus();
  return bus ? bus->GetObjectProxy(
                   "org.freedesktop.NetworkManager",
                   dbus::ObjectPath(
                       "/org/freedesktop/NetworkManager/DnsManager"))
             : nullptr;
}

// The system bus owns the signal handler. Share one subscription across
// profiles so closing and reopening windows cannot accumulate handlers.
base::RepeatingClosureList& DnsChanges() {
  static base::NoDestructor<base::RepeatingClosureList> changes;
  [[maybe_unused]] static const bool connected = [] {
    if (auto* proxy = DnsProxy()) {
      proxy->ConnectToSignal(
          kProperties, "PropertiesChanged",
          base::BindRepeating([](dbus::Signal* signal) {
            dbus::MessageReader reader(signal);
            std::string interface;
            if (reader.PopString(&interface) && interface == kDnsManager) {
              changes->Notify();
            }
          }),
          base::DoNothing());
    }
    return true;
  }();
  return *changes;
}

// Configuration is aa{sv}. Never mix in another link's servers, even if it
// has a better DNS priority or handles the system default route.
Servers ReadServers(dbus::Response* response, const std::string& device) {
  Servers result;
  if (!response) {
    return result;
  }
  dbus::MessageReader reader(response);
  auto configuration = dbus::PopDataAsValue(&reader);
  if (!configuration.is_list()) {
    return result;
  }
  for (const auto& entry : configuration.GetList()) {
    const auto* dict = entry.GetIfDict();
    const auto* name = dict ? dict->FindString("interface") : nullptr;
    if (!name || *name != device) {
      continue;
    }
    const auto* servers = dict->FindList("nameservers");
    if (!servers) {
      continue;
    }
    for (const auto& value : *servers) {
      net::IPAddress address;
      if (!value.is_string() ||
          !address.AssignFromIPLiteral(value.GetString()) || address.IsZero() ||
          address.IsLoopback() || address.IsMulticast() ||
          address.IsIPv4MappedIPv6()) {
        continue;
      }
      net::IPEndPoint server(address, 53);
      if (!std::ranges::contains(result, server)) {
        result.push_back(server);
      }
    }
  }
  return result;
}
#endif

class LinkState final : public base::SupportsUserData::Data,
                        public net::NetworkChangeNotifier::IPAddressObserver {
 public:
  explicit LinkState(std::string device) : device_(std::move(device)) {
    net::NetworkChangeNotifier::AddIPAddressObserver(this);
#if BUILDFLAG(USE_DBUS)
    subscription_ = DnsChanges().Add(
        base::BindRepeating(&LinkState::Refresh, base::Unretained(this)));
#endif
    Refresh();
  }

  ~LinkState() override {
    net::NetworkChangeNotifier::RemoveIPAddressObserver(this);
  }

  void Connect(network::mojom::NetworkContextParams* params) {
    mojo::PendingRemote<network::mojom::ProtectedDnsConfig> remote;
    params->protected_dns = remote.InitWithNewPipeAndPassReceiver();
    auto id = clients_.Add(std::move(remote));
    if (!servers_.empty()) {
      clients_.Get(id)->SetServers(servers_);
    }
  }

  std::u16string Label() const {
    // Keep the failure visible even in a narrow toolbar. The menu and
    // accessible description include the interface and the full message.
    switch (Warning()) {
      case IDS_SETTINGS_ZELIUM_DNS_ERROR:
        return u"DNS";
      case IDS_SETTINGS_ZELIUM_INTERFACE_DOWN:
        return u"×";
      case IDS_SETTINGS_ZELIUM_NETWORK_BLOCKED:
        return u"!";
      default:
        return base::UTF8ToUTF16(device_);
    }
  }

  std::u16string Describe() const {
    auto text = base::UTF8ToUTF16(device_);
    if (int warning = Warning()) {
      text += u" · " + l10n_util::GetStringUTF16(warning);
    }
    if (up_) {
      if (servers_.empty()) {
        text +=
            u" · " + l10n_util::GetStringUTF16(IDS_SETTINGS_ZELIUM_SYSTEM_DNS);
      } else {
        text += u" · DNS " +
                base::UTF8ToUTF16(servers_.front().ToStringWithoutPort());
      }
    }
    return text;
  }

  int Warning() const {
    return up_ ? error_ : IDS_SETTINGS_ZELIUM_INTERFACE_DOWN;
  }

  void OnNavigation(int error) {
    int message = 0;
    if (net::IsHostnameResolutionError(error)) {
      message = IDS_SETTINGS_ZELIUM_DNS_ERROR;
    } else if (error == net::ERR_NETWORK_ACCESS_DENIED ||
               error == net::ERR_INTERNET_DISCONNECTED ||
               error == net::ERR_ADDRESS_UNREACHABLE) {
      message = IDS_SETTINGS_ZELIUM_NETWORK_BLOCKED;
    } else if (error != net::OK) {
      return;
    }
    const bool changed = message != error_;
    error_ = message;
    // A link may recover without a change of IP address.
    if (!up_ || (changed && message)) {
      Refresh();
    }
    if (changed) {
      changed_.Notify();
    }
  }

  base::CallbackListSubscription Observe(base::RepeatingClosure callback) {
    return changed_.Add(std::move(callback));
  }

 private:
  void OnIPAddressChanged(
      net::NetworkChangeNotifier::IPAddressChangeType) override {
    Refresh();
  }

  void Refresh() {
    weak_.InvalidateWeakPtrs();
    const bool up = profiles::Interfaces(true).contains(device_);
    if (up != up_) {
      up_ = up;
      error_ = 0;
      changed_.Notify();
    }
    if (!up_) {
      UpdateServers({});
      return;
    }
#if BUILDFLAG(USE_DBUS)
    if (auto* proxy = DnsProxy()) {
      dbus::MethodCall request(kProperties, "Get");
      dbus::MessageWriter writer(&request);
      writer.AppendString(kDnsManager);
      writer.AppendString("Configuration");
      proxy->CallMethod(
          &request, 3000,
          base::BindOnce(&LinkState::OnResponse, weak_.GetWeakPtr()));
    }
#endif
  }

#if BUILDFLAG(USE_DBUS)
  void OnResponse(dbus::Response* response) {
    if (response) {
      UpdateServers(ReadServers(response, device_));
    }
  }
#endif

  void UpdateServers(Servers servers) {
    if (servers == servers_) {
      return;
    }
    servers_ = std::move(servers);
    error_ = 0;
    for (auto& client : clients_) {
      client->SetServers(servers_);
    }
    changed_.Notify();
  }

  const std::string device_;
  bool up_ = false;
  int error_ = 0;
  Servers servers_;
  mojo::RemoteSet<network::mojom::ProtectedDnsConfig> clients_;
  base::RepeatingClosureList changed_;
  base::CallbackListSubscription subscription_;
  base::WeakPtrFactory<LinkState> weak_{this};
};

LinkState* GetLink(Profile* profile) {
  static constexpr char key[] = "zelium.profile.network";
  if (auto* link = static_cast<LinkState*>(profile->GetUserData(key))) {
    return link;
  }
  auto* prefs = g_browser_process->local_state();
  if (!prefs) {
    return nullptr;
  }
  auto device =
      profiles::Interface(*prefs, profile->GetOriginalProfile()->GetPath());
  if (device.empty()) {
    return nullptr;
  }
  auto link = std::make_unique<LinkState>(std::move(device));
  auto* ptr = link.get();
  profile->SetUserData(key, std::move(link));
  return ptr;
}

}  // namespace

void ProfileNetwork::Configure(Profile* profile,
                               network::mojom::NetworkContextParams* params) {
  if (auto* link = GetLink(profile)) {
    link->Connect(params);
  }
}

bool ProfileNetwork::IsProtected(Profile* profile) {
  return GetLink(profile) != nullptr;
}

bool ProfileNetwork::HasWarning(Profile* profile) {
  auto* link = GetLink(profile);
  return link && link->Warning();
}

std::u16string ProfileNetwork::Label(Profile* profile) {
  auto* link = GetLink(profile);
  return link ? link->Label() : std::u16string();
}

std::u16string ProfileNetwork::Describe(Profile* profile) {
  auto* link = GetLink(profile);
  return link ? link->Describe()
              : l10n_util::GetStringUTF16(IDS_SETTINGS_ZELIUM_UNRESTRICTED);
}

base::CallbackListSubscription ProfileNetwork::Observe(
    Profile* profile,
    base::RepeatingClosure callback) {
  auto* link = GetLink(profile);
  return link ? link->Observe(std::move(callback))
              : base::CallbackListSubscription();
}

void ProfileNetwork::OnNavigation(Profile* profile, int error) {
  if (auto* link = GetLink(profile)) {
    link->OnNavigation(error);
  }
}

}  // namespace zelium
