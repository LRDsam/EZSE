add_library(EZSEPhysics STATIC
    include/EZSE/Physics/CharacterMovement.h
    include/EZSE/Physics/Distance.h
    include/EZSE/Physics/PhysicsScene.h
    include/EZSE/Physics/Ray.h
    include/EZSE/Physics/Raycast.h
    include/EZSE/Physics/Shapes.h
    include/EZSE/Physics/SpatialHash.h
    src/CharacterMovement.cpp
    src/Distance.cpp
    src/Gjk.cpp
    src/Gjk.h
    src/PhysicsScene.cpp
    src/Raycast.cpp
    src/Shapes.cpp
    src/SpatialHash.cpp
)
add_library(EZSE::Physics ALIAS EZSEPhysics)

target_include_directories(EZSEPhysics PUBLIC include)
ezse_set_warnings(EZSEPhysics)
# Core for the asserts, Math for the vectors; ECS only for Entity, so a hit can say what it hit.
target_link_libraries(EZSEPhysics PUBLIC EZSE::Core EZSE::Math EZSE::ECS)

if(EZSE_BUILD_TESTS)
    add_executable(PhysicsTests tests/PhysicsTests.cpp)
    target_link_libraries(PhysicsTests PRIVATE EZSE::Physics)
    # src as well: the tests also check the private core of GJK, which no other target sees.
    target_include_directories(PhysicsTests PRIVATE src)
    ezse_set_warnings(PhysicsTests)
    add_test(NAME PhysicsTests COMMAND PhysicsTests)
endif()
