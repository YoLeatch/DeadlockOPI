#include "test_framework.hpp"
#include "opi/Sha256.hpp"

#include <filesystem>
#include <fstream>

TEST_CASE(Sha256EmptyString) {
    REQUIRE_EQ(
        opi::Sha256Hex(""),
        std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
}

TEST_CASE(Sha256AbcVector) {
    REQUIRE_EQ(
        opi::Sha256Hex("abc"),
        std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}

TEST_CASE(Sha256LongNistVector) {
    REQUIRE_EQ(
        opi::Sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
        std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
}

TEST_CASE(Sha256FileMatchesMemory) {
    const auto tmp = std::filesystem::temp_directory_path() / "opi_sha256_test.bin";
    const std::string payload = "DeadlockOPI-SHA256-Test-Payload-12345";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << payload;
    }
    const auto h = opi::Sha256File(tmp);
    std::filesystem::remove(tmp);
    REQUIRE(h.has_value());
    REQUIRE_EQ(*h, opi::Sha256Hex(payload));
}

OPI_TEST_MAIN()
