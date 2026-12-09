#include "check.hpp"
#include "sha256.hpp"

#include <sstream>

using datarecall::Sha256;

int main()
{
    std::istringstream empty;
    auto result = Sha256::hash(empty);
    CHECK(result.fingerprint == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(result.bytesRead == 0 && result.error.empty());

    std::istringstream abc("abc");
    abc.exceptions(std::ios::failbit | std::ios::badbit);
    result = Sha256::hash(abc);
    CHECK(result.fingerprint == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(result.bytesRead == 3);

    std::istringstream vector(
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq");
    CHECK(Sha256::hash(vector).fingerprint ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    std::istringstream binary(std::string("\x00\xff\x80\x0a", 4));
    CHECK(Sha256::hash(binary).fingerprint ==
          "6d6f7836f1e146dc0204afb5133dae52fdc05603d8ac2dc793b481b0e0829fd1");

    std::istringstream broken;
    broken.setstate(std::ios::badbit);
    result = Sha256::hash(broken);
    CHECK(!result.fingerprint && !result.error.empty());

    std::istringstream longInput(std::string(200000, 'x'));
    int polls = 0;
    result = Sha256::hash(longInput, [&] { return ++polls == 2; });
    CHECK(result.interrupted && !result.fingerprint && result.bytesRead == 65536);
}
