# Host test flags: the same C++ rules as Core on hardware (C++17, no exceptions, no RTTI)
# plus the sanitizers, which also have to reach the linker.
Import("env")  # noqa: F821
env.Append(  # noqa: F821
    CXXFLAGS=["-std=gnu++17", "-fno-exceptions", "-fno-rtti"],
    LINKFLAGS=["-fsanitize=address,undefined"],
)
