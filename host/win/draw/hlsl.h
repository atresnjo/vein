// The apps' shaders are written in Metal's language; Direct2D takes Direct3D's. This makes one of the other.
#pragma once
#include <string>
#include <string_view>

namespace vein::art {

/// The pictures a shader may read, in the order of its inputs.
enum { CONTENT = 0, BACKDROP = 1, FROM = 2, TO = 3 };

/// The whole pixel shader for `source`, which has the function `shade`. `reads` says which pictures it asks for, a bit
/// each; they are its inputs without gaps. Lines keep their numbers. What it does not know it leaves to the compiler to
/// complain about. Any thread.
std::string translated(std::string_view source, unsigned reads);

}
