#include <errno.h>

#include "bpf/KernelUtils.h"
#include "DnsBpfHelper.h"
#include "DnsHelperPublic.h"

static android::net::DnsBpfHelper sDnsBpfHelper;

int ADnsHelper_init() {
  if (!android::bpf::isAtLeastKernelVersion(4, 9)) return 0;
  auto result = sDnsBpfHelper.init();
  if (!result.ok()) return -result.error().code();
  return 0;
}

int ADnsHelper_isUidNetworkingBlocked(uid_t uid, bool metered) {
  if (!android::bpf::isAtLeastKernelVersion(4, 9)) return 0;
  auto result = sDnsBpfHelper.isUidNetworkingBlocked(uid, metered);
  if (!result.ok()) return -result.error().code();
  return result.value();
}
