#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

namespace neon_drift {
const char* version_string() noexcept;
}

TEST_CASE("Smoke test: version and json", "[smoke]") {
    REQUIRE(std::string(neon_drift::version_string()) == "0.1.0");
    nlohmann::json j = {{"game", "Neon Drift"}, {"cpp", 20}};
    REQUIRE(j["cpp"] == 20);
}
