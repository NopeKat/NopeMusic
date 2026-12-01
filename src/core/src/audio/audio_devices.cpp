#include "audio/audio_devices.h"

#ifdef _WIN32

#include <windows.h>

#include <mmdeviceapi.h>
#include <propsys.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>

#include <utility>

namespace nope::music {

namespace {

std::string WideToUtf8(const wchar_t* text) {
  if (text == nullptr || *text == L'\0') {
    return std::string();
  }
  const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0,
                                       nullptr, nullptr);
  if (size <= 1) {
    return std::string();
  }
  std::string utf8(static_cast<std::size_t>(size) - 1, '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8.data(), size, nullptr,
                      nullptr);
  return utf8;
}

}  // namespace

std::vector<AudioDeviceInfo> EnumerateAudioOutputDevices() {
  std::vector<AudioDeviceInfo> devices;

  const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const bool uninitialize = SUCCEEDED(com);

  Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
  if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                                 CLSCTX_ALL, IID_PPV_ARGS(&enumerator)))) {
    std::string default_id;
    Microsoft::WRL::ComPtr<IMMDevice> default_device;
    if (SUCCEEDED(
            enumerator->GetDefaultAudioEndpoint(eRender, eConsole,
                                                &default_device))) {
      LPWSTR id = nullptr;
      if (SUCCEEDED(default_device->GetId(&id)) && id != nullptr) {
        default_id = WideToUtf8(id);
        CoTaskMemFree(id);
      }
    }

    Microsoft::WRL::ComPtr<IMMDeviceCollection> collection;
    if (SUCCEEDED(enumerator->EnumAudioEndpoints(
            eRender, DEVICE_STATE_ACTIVE, &collection))) {
      UINT count = 0;
      if (SUCCEEDED(collection->GetCount(&count))) {
        for (UINT i = 0; i < count; ++i) {
          Microsoft::WRL::ComPtr<IMMDevice> device;
          if (FAILED(collection->Item(i, &device))) {
            continue;
          }

          AudioDeviceInfo info;
          LPWSTR id = nullptr;
          if (SUCCEEDED(device->GetId(&id)) && id != nullptr) {
            info.id = WideToUtf8(id);
            CoTaskMemFree(id);
          }
          if (info.id.empty()) {
            continue;
          }

          Microsoft::WRL::ComPtr<IPropertyStore> store;
          if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store))) {
            PROPVARIANT name;
            PropVariantInit(&name);
            if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &name)) &&
                name.vt == VT_LPWSTR) {
              info.name = WideToUtf8(name.pwszVal);
            }
            PropVariantClear(&name);
          }
          if (info.name.empty()) {
            info.name = info.id;
          }
          info.is_default = !default_id.empty() && info.id == default_id;
          devices.push_back(std::move(info));
        }
      }
    }
  }

  if (uninitialize) {
    CoUninitialize();
  }
  return devices;
}

}  // namespace nope::music

#else

namespace nope::music {

std::vector<AudioDeviceInfo> EnumerateAudioOutputDevices() {
  return std::vector<AudioDeviceInfo>();
}

}  // namespace nope::music

#endif  // _WIN32
