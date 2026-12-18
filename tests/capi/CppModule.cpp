#include "pixie/runtime/Project.hpp"

// This fixture exercises the real C++ module entry and its consumer identity.
// Admission happens before the deliberately empty factory can be called.
std::unique_ptr<pixie::Project> pixie::CreateProject() { return nullptr; }
