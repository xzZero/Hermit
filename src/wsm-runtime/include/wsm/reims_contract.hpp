#pragma once
// The reims-ctl that Hermit is written against. The revision is the
// pinned reims-vgpu checkout (plan Global Constraints "Pins"); B1 moves it to scripts/reims-pins.env
// and checks both agree.
namespace wsm::runtime {

inline constexpr const char* kReimsRev = "3731afd9b13416a24f74ec27a90b3913aef2dcc0";
// `reims-ctl --version` of the reims-ctl Hermit ships (L-810): clap's "<name> <version>", the
// version being crates/reims-ctl/Cargo.toml's "0.1.0" and, from
// packaging/patches/reims-ctl-version-commit.patch, the commit it was built from (kReimsRev).
// hermit_reims_args_tests checks the two agree.
inline constexpr const char* kReimsCtlVersion = "reims-ctl 0.1.0 (3731afd9b13416a24f74ec27a90b3913aef2dcc0)";

} // namespace wsm::runtime
