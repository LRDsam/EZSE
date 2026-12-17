add_library(EZSEECS STATIC
    include/EZSE/ECS/ComponentArray.h
    include/EZSE/ECS/ComponentManager.h
    include/EZSE/ECS/ComponentType.h
    include/EZSE/ECS/Entity.h
    include/EZSE/ECS/EntityManager.h
    include/EZSE/ECS/EntitySet.h
    include/EZSE/ECS/Query.h
    include/EZSE/ECS/QueryManager.h
    include/EZSE/ECS/Resource.h
    include/EZSE/ECS/Signature.h
    include/EZSE/ECS/System.h
    include/EZSE/ECS/SystemManager.h
    include/EZSE/ECS/SystemPhase.h
    include/EZSE/ECS/World.h
    src/ComponentManager.cpp
    src/EntityManager.cpp
    src/EntitySet.cpp
    src/Query.cpp
    src/QueryManager.cpp
    src/SystemManager.cpp
    src/World.cpp
)
add_library(EZSE::ECS ALIAS EZSEECS)

target_include_directories(EZSEECS PUBLIC include)
ezse_set_warnings(EZSEECS)
target_link_libraries(EZSEECS PUBLIC EZSE::Core)

if(EZSE_BUILD_TESTS)
    add_executable(ECSTests tests/ECSTests.cpp)
    target_link_libraries(ECSTests PRIVATE EZSE::ECS)
    ezse_set_warnings(ECSTests)
    add_test(NAME ECSTests COMMAND ECSTests)
endif()
