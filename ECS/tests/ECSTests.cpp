#include "EZSE/ECS/ComponentArray.h"
#include "EZSE/ECS/ComponentManager.h"
#include "EZSE/ECS/ComponentType.h"
#include "EZSE/ECS/EntityManager.h"
#include "EZSE/ECS/EntitySet.h"
#include "EZSE/ECS/Query.h"
#include "EZSE/ECS/QueryManager.h"
#include "EZSE/ECS/Signature.h"
#include "EZSE/ECS/SystemManager.h"
#include "EZSE/ECS/SystemPhase.h"
#include "EZSE/ECS/World.h"

#include <cstddef>
#include <iostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

int failureCount = 0;

// A component that only exists for the tests.
struct Health {
    int value = 0;
};

// A second component type, to check that types get different numbers.
struct Speed {
    float value = 0.0f;
};

// Gets a type number but is never registered, so a ComponentManager has an empty slot for it.
struct Unregistered {};

// Registered after Unregistered got its number, so its slot lies beyond the empty one.
struct Armor {
    int value = 0;
};

// A component that owns memory, as an inventory will later: moving it must not lose its content.
struct Name {
    std::string text;
};

void Check(bool condition, const char* description) {
    if (condition) {
        std::cout << "[PASS] " << description << '\n';
    } else {
        std::cout << "[FAIL] " << description << '\n';
        ++failureCount;
    }
}

void TestCreateEntity() {
    ezse::EntityManager entities;
    const ezse::Entity first = entities.CreateEntity();
    const ezse::Entity second = entities.CreateEntity();

    Check(first.id == 1, "CreateEntity: the first entity has id 1");
    Check(second.id == 2, "CreateEntity: the second entity has id 2");
    Check(entities.IsAlive(first), "CreateEntity: the first entity is alive");
    Check(entities.IsAlive(second), "CreateEntity: the second entity is alive");
}

void TestDestroyEntity() {
    ezse::EntityManager entities;
    const ezse::Entity first = entities.CreateEntity();
    const ezse::Entity second = entities.CreateEntity();
    entities.DestroyEntity(first);

    Check(!entities.IsAlive(first), "DestroyEntity: the destroyed entity is no longer alive");
    Check(entities.IsAlive(second), "DestroyEntity: the other entity is still alive");
}

void TestReuse() {
    ezse::EntityManager entities;
    const ezse::Entity first = entities.CreateEntity();
    const ezse::Entity other = entities.CreateEntity();
    entities.DestroyEntity(first);
    const ezse::Entity next = entities.CreateEntity();

    Check(next.id == first.id, "Reuse: an entity after a destroy gets the free id");
    Check(next.generation != first.generation, "Reuse: the generation differs");
    Check(entities.IsAlive(next), "Reuse: the new entity is alive");
    Check(!entities.IsAlive(first), "Reuse: the destroyed entity stays dead");
    Check(entities.IsAlive(other), "Reuse: the other entity is still alive");
    Check(entities.GetCreatedCount() == 2, "Reuse: the highest id does not grow");
    Check(entities.CreateEntity().id == 3, "Reuse: without a free id there is a new one");
}

void TestReuseTwice() {
    ezse::EntityManager entities;
    const ezse::Entity first = entities.CreateEntity();
    entities.DestroyEntity(first);
    const ezse::Entity second = entities.CreateEntity();
    // The assert in DestroyEntity would stop the program.
    if (!entities.IsAlive(second)) {
        Check(false, "Reuse twice: the second entity is alive");
        return;
    }
    entities.DestroyEntity(second);
    const ezse::Entity third = entities.CreateEntity();

    Check(third.id == first.id, "Reuse twice: the id comes back again");
    Check(entities.IsAlive(third), "Reuse twice: the third entity is alive");
    Check(!entities.IsAlive(first) && !entities.IsAlive(second),
          "Reuse twice: both earlier entities stay dead");
}

void TestGetLivingEntity() {
    ezse::EntityManager entities;
    const ezse::Entity first = entities.CreateEntity();
    Check(entities.GetLivingEntity(first.id) == first, "GetLivingEntity: gives the entity");
    Check(entities.GetLivingEntity(0) == ezse::Entity{}, "GetLivingEntity: nothing for id 0");
    Check(entities.GetLivingEntity(2) == ezse::Entity{},
          "GetLivingEntity: nothing for an id that was never handed out");

    entities.DestroyEntity(first);
    Check(entities.GetLivingEntity(first.id) == ezse::Entity{},
          "GetLivingEntity: nothing for a destroyed entity");
    const ezse::Entity next = entities.CreateEntity();
    Check(entities.GetLivingEntity(next.id) == next,
          "GetLivingEntity: the new entity after reuse");
}

void TestInvalidEntity() {
    ezse::EntityManager entities;
    Check(!entities.IsAlive(ezse::Entity{}), "IsAlive: a default Entity is not alive");

    entities.CreateEntity();
    Check(!entities.IsAlive(ezse::Entity{0}), "IsAlive: id 0 is not alive");
    Check(!entities.IsAlive(ezse::Entity{2}),
          "IsAlive: an id that was never handed out is not alive");
}

// Entities 4, 2 and 5 get a component, in that order; 1 and 3 do not.
void FillComponents(ezse::ComponentArray<Health>& components) {
    components.Add(ezse::Entity{4}, Health{40});
    components.Add(ezse::Entity{2}, Health{20});
    components.Add(ezse::Entity{5}, Health{50});
}

void TestComponentAdd() {
    ezse::ComponentArray<Health> components;
    FillComponents(components);

    Check(components.Has(ezse::Entity{4}), "ComponentArray Add: entity 4 has the component");
    Check(components.Has(ezse::Entity{2}), "ComponentArray Add: entity 2 has the component");
    Check(components.Has(ezse::Entity{5}), "ComponentArray Add: entity 5 has the component");
    Check(components.Get(ezse::Entity{4}).value == 40,
          "ComponentArray Add: entity 4 gets its own value");
    Check(components.Get(ezse::Entity{2}).value == 20,
          "ComponentArray Add: entity 2 gets its own value");
    Check(components.Get(ezse::Entity{5}).value == 50,
          "ComponentArray Add: entity 5 gets its own value");
}

void TestComponentHas() {
    ezse::ComponentArray<Health> components;
    Check(!components.Has(ezse::Entity{1}), "ComponentArray Has: nothing in an empty array");

    FillComponents(components);
    Check(!components.Has(ezse::Entity{1}), "ComponentArray Has: entity 1 has no component");
    Check(!components.Has(ezse::Entity{3}),
          "ComponentArray Has: entity 3, between two others, has no component");
    Check(!components.Has(ezse::Entity{7}),
          "ComponentArray Has: an id beyond the sparse array has no component");
    Check(!components.Has(ezse::Entity{}), "ComponentArray Has: entity 0 has no component");
}

void TestComponentGetReference() {
    ezse::ComponentArray<Health> components;
    FillComponents(components);
    components.Get(ezse::Entity{2}).value = 25;

    Check(components.Get(ezse::Entity{2}).value == 25,
          "ComponentArray Get: a change through the reference is kept");
}

void TestComponentRemove() {
    ezse::ComponentArray<Health> components;
    FillComponents(components);
    components.Remove(ezse::Entity{4});

    Check(!components.Has(ezse::Entity{4}),
          "ComponentArray Remove: entity 4 no longer has the component");
    Check(components.Get(ezse::Entity{5}).value == 50,
          "ComponentArray Remove: the moved entity 5 keeps its value");
    Check(components.Get(ezse::Entity{2}).value == 20,
          "ComponentArray Remove: entity 2 keeps its value");
}

void TestComponentRemoveLast() {
    ezse::ComponentArray<Health> components;
    FillComponents(components);
    components.Remove(ezse::Entity{5});

    Check(!components.Has(ezse::Entity{5}),
          "ComponentArray Remove last: entity 5 no longer has the component");
    Check(components.Get(ezse::Entity{4}).value == 40,
          "ComponentArray Remove last: entity 4 keeps its value");
    Check(components.Get(ezse::Entity{2}).value == 20,
          "ComponentArray Remove last: entity 2 keeps its value");

    components.Remove(ezse::Entity{2});
    components.Remove(ezse::Entity{4});
    Check(!components.Has(ezse::Entity{4}),
          "ComponentArray Remove last: the only component can be removed");
}

void TestComponentRemoveOwningMemory() {
    ezse::ComponentArray<Name> names;
    names.Add(ezse::Entity{1}, Name{"first, longer than the small string buffer"});
    names.Add(ezse::Entity{2}, Name{"second, longer than the small string buffer"});
    names.Add(ezse::Entity{3}, Name{"third, longer than the small string buffer"});

    names.Remove(ezse::Entity{3});
    Check(names.Get(ezse::Entity{1}).text == "first, longer than the small string buffer" &&
              names.Get(ezse::Entity{2}).text == "second, longer than the small string buffer",
          "ComponentArray Remove last: components that own memory keep their content");

    names.Remove(ezse::Entity{1});
    Check(names.Get(ezse::Entity{2}).text == "second, longer than the small string buffer",
          "ComponentArray Remove: the moved component keeps its content");

    names.Remove(ezse::Entity{2});
    names.Add(ezse::Entity{2}, Name{"again"});
    Check(names.Has(ezse::Entity{2}) && names.Get(ezse::Entity{2}).text == "again",
          "ComponentArray Remove the only one: it can be added again");
}

void TestComponentAddAfterRemove() {
    ezse::ComponentArray<Health> components;
    FillComponents(components);
    components.Remove(ezse::Entity{4});
    components.Add(ezse::Entity{4}, Health{44});

    Check(components.Get(ezse::Entity{4}).value == 44,
          "ComponentArray Add after Remove: entity 4 gets its new value");
    Check(components.Get(ezse::Entity{5}).value == 50,
          "ComponentArray Add after Remove: entity 5 keeps its value");
}

void TestComponentType() {
    Check(ezse::ComponentType<Health>() == ezse::ComponentType<Health>(),
          "ComponentType: the same type always gets the same number");
    Check(ezse::ComponentType<Health>() != ezse::ComponentType<Speed>(),
          "ComponentType: two types get different numbers");
}

void TestComponentEntityDestroyed() {
    ezse::ComponentArray<Health> components;
    FillComponents(components);
    ezse::IComponentArray& base = components;

    base.EntityDestroyed(ezse::Entity{4});
    Check(!components.Has(ezse::Entity{4}),
          "EntityDestroyed: the component of entity 4 is removed");
    Check(components.Get(ezse::Entity{5}).value == 50,
          "EntityDestroyed: the moved entity 5 keeps its value");

    base.EntityDestroyed(ezse::Entity{1});
    Check(components.Has(ezse::Entity{2}) && components.Has(ezse::Entity{5}),
          "EntityDestroyed: an entity without the component changes nothing");
}

void TestComponentManager() {
    ezse::ComponentManager components;
    components.Register<Health>();
    components.Register<Speed>();

    components.Add(ezse::Entity{1}, Health{10});
    components.Add(ezse::Entity{1}, Speed{2.5f});
    components.Add(ezse::Entity{2}, Health{20});

    // Has is const, so this also uses the const GetArray.
    const ezse::ComponentManager& constComponents = components;
    Check(constComponents.Has<Health>(ezse::Entity{1}), "ComponentManager: entity 1 has Health");
    Check(constComponents.Has<Speed>(ezse::Entity{1}), "ComponentManager: entity 1 has Speed");
    Check(!constComponents.Has<Speed>(ezse::Entity{2}), "ComponentManager: entity 2 has no Speed");
    Check(components.Get<Health>(ezse::Entity{2}).value == 20,
          "ComponentManager: Get finds the Health of entity 2");
    Check(components.Get<Speed>(ezse::Entity{1}).value == 2.5f,
          "ComponentManager: Get finds the Speed of entity 1");

    components.Remove<Health>(ezse::Entity{1});
    Check(!components.Has<Health>(ezse::Entity{1}),
          "ComponentManager: Remove takes away only Health");
    Check(components.Has<Speed>(ezse::Entity{1}),
          "ComponentManager: Remove leaves Speed of the same entity");
}

void TestComponentManagerEntityDestroyed() {
    ezse::ComponentType<Unregistered>();
    ezse::ComponentManager components;
    components.Register<Health>();
    components.Register<Armor>();
    Check(ezse::ComponentType<Unregistered>() < ezse::ComponentType<Armor>(),
          "ComponentManager EntityDestroyed: the manager has an empty slot before Armor");

    components.Add(ezse::Entity{1}, Health{10});
    components.Add(ezse::Entity{1}, Armor{5});
    components.Add(ezse::Entity{2}, Health{20});
    components.EntityDestroyed(ezse::Entity{1});

    Check(!components.Has<Health>(ezse::Entity{1}),
          "ComponentManager EntityDestroyed: Health of entity 1 is removed");
    Check(!components.Has<Armor>(ezse::Entity{1}),
          "ComponentManager EntityDestroyed: Armor of entity 1 is removed");
    Check(components.Get<Health>(ezse::Entity{2}).value == 20,
          "ComponentManager EntityDestroyed: entity 2 keeps its Health");
}

void TestSignature() {
    ezse::ComponentManager components;
    components.Register<Health>();
    components.Register<Speed>();
    const std::uint32_t health = ezse::ComponentType<Health>();
    const std::uint32_t speed = ezse::ComponentType<Speed>();

    Check(components.GetSignature(ezse::Entity{}).none(),
          "Signature: entity 0 has an empty signature");
    Check(components.GetSignature(ezse::Entity{1}).none(),
          "Signature: an entity without components has an empty signature");

    components.Add(ezse::Entity{1}, Health{10});
    components.Add(ezse::Entity{1}, Speed{2.5f});
    components.Add(ezse::Entity{2}, Health{20});

    const ezse::Signature first = components.GetSignature(ezse::Entity{1});
    Check(first.test(health) && first.test(speed) && first.count() == 2,
          "Signature: Add sets the bits of Health and Speed for entity 1");
    const ezse::Signature second = components.GetSignature(ezse::Entity{2});
    Check(second.test(health) && second.count() == 1,
          "Signature: Add sets only the Health bit for entity 2");
    Check(components.GetSignature(ezse::Entity{99}).none(),
          "Signature: an id beyond all entities has an empty signature");

    components.Remove<Speed>(ezse::Entity{1});
    const ezse::Signature afterRemove = components.GetSignature(ezse::Entity{1});
    Check(afterRemove.test(health) && !afterRemove.test(speed),
          "Signature: Remove clears only the Speed bit");

    components.EntityDestroyed(ezse::Entity{2});
    Check(components.GetSignature(ezse::Entity{2}).none(),
          "Signature: EntityDestroyed clears the whole signature");
    Check(components.GetSignature(ezse::Entity{1}).test(health),
          "Signature: EntityDestroyed leaves other entities alone");

    components.EntityDestroyed(ezse::Entity{50});
    Check(components.GetSignature(ezse::Entity{50}).none(),
          "Signature: EntityDestroyed on an entity that never had a component is harmless");
}

// Two entities that had the same id, one after the other.
constexpr ezse::Entity c_oldEntity{.id = 2, .generation = 1};
constexpr ezse::Entity c_newEntity{.id = 2, .generation = 2};

void TestComponentOldEntity() {
    ezse::ComponentArray<Health> components;
    components.Add(c_oldEntity, Health{10});
    Check(!components.Has(c_newEntity),
          "ComponentArray old entity: another generation has no component");
    components.Remove(c_oldEntity);
    components.Add(c_newEntity, Health{20});
    Check(!components.Has(c_oldEntity) && components.Has(c_newEntity),
          "ComponentArray old entity: after reuse only the new entity has the component");

    components.EntityDestroyed(c_oldEntity);
    Check(components.Has(c_newEntity) && components.Get(c_newEntity).value == 20,
          "ComponentArray old entity: destroying the old entity keeps the new component");
}

void TestEntitySetOldEntity() {
    ezse::EntitySet set;
    set.Insert(c_oldEntity);
    Check(!set.Contains(c_newEntity), "EntitySet old entity: another generation is not in the set");
    set.Remove(c_oldEntity);
    set.Insert(c_newEntity);
    Check(!set.Contains(c_oldEntity) && set.Contains(c_newEntity),
          "EntitySet old entity: after reuse only the new entity is in the set");

    set.Remove(c_oldEntity);
    Check(set.Contains(c_newEntity) && set.GetEntities().size() == 1,
          "EntitySet old entity: removing the old entity keeps the new one");
}

void TestEntitySetInsert() {
    ezse::EntitySet set;
    Check(set.GetEntities().empty(), "EntitySet: a new set is empty");
    Check(!set.Contains(ezse::Entity{}), "EntitySet: entity 0 is never in the set");

    set.Insert(ezse::Entity{4});
    set.Insert(ezse::Entity{2});
    set.Insert(ezse::Entity{4});

    Check(set.Contains(ezse::Entity{4}) && set.Contains(ezse::Entity{2}),
          "EntitySet Insert: both entities are in the set");
    Check(!set.Contains(ezse::Entity{3}),
          "EntitySet Insert: an entity between them is not in the set");
    Check(!set.Contains(ezse::Entity{9}),
          "EntitySet Insert: an id beyond the sparse array is not in the set");
    Check(set.GetEntities().size() == 2,
          "EntitySet Insert: inserting an entity twice keeps it once");
}

void TestEntitySetRemove() {
    ezse::EntitySet set;
    set.Insert(ezse::Entity{4});
    set.Insert(ezse::Entity{2});
    set.Insert(ezse::Entity{5});

    set.Remove(ezse::Entity{4});
    Check(!set.Contains(ezse::Entity{4}), "EntitySet Remove: entity 4 is no longer in the set");
    Check(set.Contains(ezse::Entity{5}) && set.Contains(ezse::Entity{2}),
          "EntitySet Remove: the moved entity 5 and entity 2 are still in the set");

    set.Remove(ezse::Entity{4});
    set.Remove(ezse::Entity{7});
    Check(set.GetEntities().size() == 2,
          "EntitySet Remove: removing an absent entity changes nothing");

    set.Remove(ezse::Entity{2});
    set.Remove(ezse::Entity{5});
    Check(set.GetEntities().empty(),
          "EntitySet Remove: the set can be emptied, also from the back");
}

void TestEntitySetGetEntities() {
    ezse::EntitySet set;
    set.Insert(ezse::Entity{3});
    set.Insert(ezse::Entity{1});

    std::uint32_t idSum = 0;
    for (ezse::Entity entity : set.GetEntities()) {
        idSum += entity.id;
    }
    Check(idSum == 4, "EntitySet GetEntities: a loop visits every entity once");
}

void TestMakeSignature() {
    const std::uint32_t health = ezse::ComponentType<Health>();
    const std::uint32_t speed = ezse::ComponentType<Speed>();

    const ezse::Signature both = ezse::MakeSignature<Health, Speed>();
    Check(both.test(health) && both.test(speed) && both.count() == 2,
          "MakeSignature: two types set exactly their two bits");
    const ezse::Signature one = ezse::MakeSignature<Speed>();
    Check(one.test(speed) && one.count() == 1, "MakeSignature: one type sets one bit");
    Check(ezse::MakeSignature<>().none(), "MakeSignature: no types gives an empty signature");
}

// A system that only exists for the tests. It keeps a reference, to check that Add
// passes constructor arguments on as references.
class CountingSystem : public ezse::System {
public:
    explicit CountingSystem(int& counter) : counter(counter) {}
    int& counter;

protected:
    void Update(ezse::World&, float) override {}
};

// A system without constructor arguments.
class PlainSystem : public ezse::System {
protected:
    void Update(ezse::World&, float) override {}
};

// Writes its number and the delta time to a shared log on every Update, to check the order.
class LoggingSystem : public ezse::System {
public:
    LoggingSystem(int number, std::vector<int>& numbers, std::vector<float>& deltaTimes)
        : number(number), numbers(numbers), deltaTimes(deltaTimes) {}

protected:
    void Update(ezse::World&, float deltaTime) override {
        numbers.push_back(number);
        deltaTimes.push_back(deltaTime);
    }

private:
    int number;
    std::vector<int>& numbers;
    std::vector<float>& deltaTimes;
};

// Raises the Health of each of its entities by one, to check that a system reaches its
// components through the World.
class HealSystem : public ezse::System {
protected:
    void Update(ezse::World& world, float) override {
        for (ezse::Entity entity : GetEntities()) {
            world.GetComponent<Health>(entity).value += 1;
        }
    }
};

// The index of the Update group of the simulation phase, for tests on the SystemManager directly.
constexpr std::size_t c_simulationUpdate = static_cast<std::size_t>(ezse::SimulationGroup::Update);

bool Contains(std::span<const ezse::Entity> entities, ezse::Entity entity) {
    for (ezse::Entity member : entities) {
        if (member.id == entity.id) {
            return true;
        }
    }
    return false;
}

bool QueryHas(const ezse::Query& query, ezse::Entity entity) {
    return Contains(query.GetEntities(), entity);
}

bool SystemHas(const ezse::System& system, ezse::Entity entity) {
    return Contains(system.GetEntities(), entity);
}

// Two lists share their storage when they come from the same query. Only meaningful for lists
// that are not empty: an empty list may have no storage at all.
bool SameList(std::span<const ezse::Entity> first, std::span<const ezse::Entity> second) {
    return !first.empty() && first.data() == second.data();
}

void TestSystemManagerAdd() {
    ezse::SystemManager systems;
    int counter = 0;
    CountingSystem& counting = systems.Add<CountingSystem>(ezse::SystemPhase::Simulation,
                                                           c_simulationUpdate, counter);
    counter = 7;
    Check(counting.counter == 7, "SystemManager Add: a reference argument stays a reference");

    for (int i = 0; i < 20; ++i) {
        systems.Add<PlainSystem>(ezse::SystemPhase::Simulation, c_simulationUpdate);
    }
    counter = 8;
    Check(counting.counter == 8,
          "SystemManager Add: the returned reference stays valid as systems are added");
}

void TestQueryManagerAddFind() {
    ezse::QueryManager queries;
    Check(queries.Find(ezse::MakeSignature<Health>()) == nullptr,
          "QueryManager Find: nothing in an empty manager");

    ezse::Query& healthQuery = queries.Add(ezse::MakeSignature<Health>());
    Check(healthQuery.GetEntities().empty(), "QueryManager Add: a new query has no entities");
    Check(queries.Find(ezse::MakeSignature<Health>()) == &healthQuery,
          "QueryManager Find: gives the query that was added for the signature");
    Check(queries.Find(ezse::MakeSignature<Health, Speed>()) == nullptr,
          "QueryManager Find: a signature with more components is another query");

    for (std::size_t bit = 10; bit < 30; ++bit) {
        ezse::Signature signature;
        signature.set(bit);
        queries.Add(signature);
    }
    Check(queries.Find(ezse::MakeSignature<Health>()) == &healthQuery,
          "QueryManager Add: a query stays at its place as more queries are added");
}

void TestQueryManagerSignatureChanged() {
    ezse::QueryManager queries;
    ezse::Query& healthQuery = queries.Add(ezse::MakeSignature<Health>());
    ezse::Query& movingQuery = queries.Add(ezse::MakeSignature<Health, Speed>());

    queries.EntitySignatureChanged(ezse::Entity{1}, ezse::MakeSignature<Health, Speed>());
    queries.EntitySignatureChanged(ezse::Entity{2}, ezse::MakeSignature<Health>());
    queries.EntitySignatureChanged(ezse::Entity{3}, ezse::MakeSignature<Speed>());

    Check(QueryHas(healthQuery, ezse::Entity{1}),
          "QueryManager: an entity with more components than the query needs belongs to it");
    Check(QueryHas(healthQuery, ezse::Entity{2}),
          "QueryManager: an entity with exactly the components belongs to the query");
    Check(!QueryHas(healthQuery, ezse::Entity{3}),
          "QueryManager: an entity without a needed component does not belong to the query");
    Check(QueryHas(movingQuery, ezse::Entity{1}) && movingQuery.GetEntities().size() == 1,
          "QueryManager: only entity 1 has both components of the second query");

    queries.EntitySignatureChanged(ezse::Entity{1}, ezse::MakeSignature<Health, Speed>());
    Check(healthQuery.GetEntities().size() == 2 && movingQuery.GetEntities().size() == 1,
          "QueryManager: the same signature again adds nothing twice");

    queries.EntitySignatureChanged(ezse::Entity{1}, ezse::MakeSignature<Health>());
    Check(!QueryHas(movingQuery, ezse::Entity{1}),
          "QueryManager: an entity that loses a component leaves the query");
    Check(QueryHas(healthQuery, ezse::Entity{1}),
          "QueryManager: the same entity stays in a query it still matches");
}

void TestQueryManagerOneQuery() {
    ezse::QueryManager queries;
    ezse::Query& first = queries.Add(ezse::MakeSignature<Health>());
    ezse::Query& second = queries.Add(ezse::MakeSignature<Speed>());

    ezse::QueryManager::EntitySignatureChanged(second, ezse::Entity{1},
                                               ezse::MakeSignature<Health, Speed>());
    Check(QueryHas(second, ezse::Entity{1}),
          "QueryManager one query: the entity enters the given query");
    Check(!QueryHas(first, ezse::Entity{1}),
          "QueryManager one query: other queries are left alone");
}

void TestQueryManagerEntityDestroyed() {
    ezse::QueryManager queries;
    ezse::Query& healthQuery = queries.Add(ezse::MakeSignature<Health>());
    ezse::Query& movingQuery = queries.Add(ezse::MakeSignature<Health, Speed>());
    queries.EntitySignatureChanged(ezse::Entity{1}, ezse::MakeSignature<Health, Speed>());
    queries.EntitySignatureChanged(ezse::Entity{2}, ezse::MakeSignature<Health>());

    queries.EntityDestroyed(ezse::Entity{1});
    Check(!QueryHas(healthQuery, ezse::Entity{1}) && !QueryHas(movingQuery, ezse::Entity{1}),
          "QueryManager EntityDestroyed: the entity leaves every query");
    Check(QueryHas(healthQuery, ezse::Entity{2}),
          "QueryManager EntityDestroyed: other entities stay");
}

void TestQueryManagerEmptySignature() {
    ezse::QueryManager queries;
    ezse::Query& emptyQuery = queries.Add(ezse::MakeSignature<>());
    ezse::Query& healthQuery = queries.Add(ezse::MakeSignature<Health>());

    queries.EntitySignatureChanged(ezse::Entity{1}, ezse::MakeSignature<Health>());
    queries.EntitySignatureChanged(ezse::Entity{2}, ezse::Signature{});
    Check(emptyQuery.GetEntities().empty(), "Empty signature: the query gets no entities");
    Check(QueryHas(healthQuery, ezse::Entity{1}),
          "Empty signature: other queries still get their entities");

    queries.EntitySignatureChanged(ezse::Entity{1}, ezse::Signature{});
    Check(!QueryHas(healthQuery, ezse::Entity{1}) && emptyQuery.GetEntities().empty(),
          "Empty signature: an entity that loses its last component leaves its queries");
}

void TestWorldComponents() {
    ezse::World world;
    world.RegisterComponent<Health>();
    const ezse::Entity entity = world.CreateEntity();

    Check(world.IsAlive(entity), "World: a created entity is alive");
    Check(!world.HasComponent<Health>(entity), "World: a new entity has no components");

    world.AddComponent(entity, Health{10});
    Check(world.HasComponent<Health>(entity) && world.GetComponent<Health>(entity).value == 10,
          "World AddComponent: the entity has the component with its value");

    world.RemoveComponent<Health>(entity);
    Check(!world.HasComponent<Health>(entity), "World RemoveComponent: the component is gone");
}

void TestWorldSystems() {
    ezse::World world;
    world.RegisterComponent<Health>();
    world.RegisterComponent<Speed>();
    PlainSystem& healthSystem = world.AddSystem<PlainSystem>(ezse::SimulationGroup::Update,
                                                             ezse::MakeSignature<Health>());

    const ezse::Entity healthy = world.CreateEntity();
    const ezse::Entity fast = world.CreateEntity();
    world.AddComponent(healthy, Health{10});
    world.AddComponent(fast, Speed{2.0f});

    Check(SystemHas(healthSystem, healthy),
          "World AddComponent: an entity enters a system it now matches");
    Check(!SystemHas(healthSystem, fast),
          "World AddComponent: an entity stays out of a system it does not match");

    world.RemoveComponent<Health>(healthy);
    Check(!SystemHas(healthSystem, healthy),
          "World RemoveComponent: an entity leaves a system it no longer matches");
}

void TestWorldDestroyEntity() {
    ezse::World world;
    world.RegisterComponent<Health>();
    PlainSystem& healthSystem = world.AddSystem<PlainSystem>(ezse::SimulationGroup::Update,
                                                             ezse::MakeSignature<Health>());

    const ezse::Entity first = world.CreateEntity();
    const ezse::Entity second = world.CreateEntity();
    world.AddComponent(first, Health{10});
    world.AddComponent(second, Health{20});
    world.DestroyEntity(first);

    Check(!world.IsAlive(first), "World DestroyEntity: the entity is no longer alive");
    Check(!world.HasComponent<Health>(first), "World DestroyEntity: its components are gone");
    Check(!SystemHas(healthSystem, first), "World DestroyEntity: it leaves every system");
    Check(SystemHas(healthSystem, second) && world.GetComponent<Health>(second).value == 20,
          "World DestroyEntity: other entities keep their components and systems");
}

void TestWorldReuse() {
    ezse::World world;
    world.RegisterComponent<Health>();
    world.RegisterComponent<Speed>();
    const ezse::Query& early = world.AddQuery(ezse::MakeSignature<Health>());
    const ezse::Entity old = world.CreateEntity();
    world.AddComponent(old, Health{10});
    world.DestroyEntity(old);
    const ezse::Entity next = world.CreateEntity();

    Check(next.id == old.id && !world.IsAlive(old), "World reuse: the new entity has the old id");
    Check(!world.HasComponent<Health>(next),
          "World reuse: the new entity starts without components");
    world.AddComponent(next, Health{20});
    Check(!world.HasComponent<Health>(old), "World reuse: the old entity has no component");
    Check(world.GetComponent<Health>(next).value == 20,
          "World reuse: the new entity has its own component");
    Check(early.GetEntities().size() == 1 && early.GetEntities()[0] == next,
          "World reuse: a query holds only the new entity");

    world.AddComponent(next, Speed{});
    const ezse::Query& late = world.AddQuery(ezse::MakeSignature<Speed>());
    Check(late.GetEntities().size() == 1 && late.GetEntities()[0] == next,
          "World reuse: a query added later finds the new entity with its generation");
}

void TestWorldAddSystemLater() {
    ezse::World world;
    world.RegisterComponent<Health>();
    const ezse::Entity first = world.CreateEntity();
    const ezse::Entity second = world.CreateEntity();
    const ezse::Entity destroyed = world.CreateEntity();
    const ezse::Entity bare = world.CreateEntity();
    world.AddComponent(first, Health{10});
    world.AddComponent(second, Health{20});
    world.AddComponent(destroyed, Health{30});
    world.DestroyEntity(destroyed);

    PlainSystem& healthSystem = world.AddSystem<PlainSystem>(ezse::SimulationGroup::Update,
                                                             ezse::MakeSignature<Health>());
    Check(SystemHas(healthSystem, first) && SystemHas(healthSystem, second),
          "World AddSystem: a later system gets the existing entities it matches");
    Check(!SystemHas(healthSystem, destroyed),
          "World AddSystem: a later system skips destroyed entities");
    Check(!SystemHas(healthSystem, bare),
          "World AddSystem: a later system skips entities it does not match");
}

void TestWorldUpdateOrder() {
    ezse::World world;
    world.RegisterComponent<Health>();
    std::vector<int> numbers;
    std::vector<float> deltaTimes;
    world.AddSystem<LoggingSystem>(ezse::SimulationGroup::Update, ezse::MakeSignature<Health>(), 1,
                                   numbers, deltaTimes);
    world.AddSystem<LoggingSystem>(ezse::SimulationGroup::Update, ezse::MakeSignature<Health>(), 2,
                                   numbers, deltaTimes);

    world.Update(ezse::SystemPhase::Simulation, 0.5f);
    Check(numbers == std::vector<int>{1, 2},
          "World Update: every system runs once, in the order they were added");
    Check(deltaTimes == std::vector<float>{0.5f, 0.5f},
          "World Update: every system gets the delta time");
}

void TestWorldUpdateComponents() {
    ezse::World world;
    world.RegisterComponent<Health>();
    world.RegisterComponent<Speed>();
    world.AddSystem<HealSystem>(ezse::SimulationGroup::Update, ezse::MakeSignature<Health>());

    const ezse::Entity healthy = world.CreateEntity();
    const ezse::Entity fast = world.CreateEntity();
    world.AddComponent(healthy, Health{10});
    world.AddComponent(fast, Speed{2.0f});

    world.Update(ezse::SystemPhase::Simulation, 0.016f);
    world.Update(ezse::SystemPhase::Simulation, 0.016f);
    Check(world.GetComponent<Health>(healthy).value == 12,
          "World Update: a system changes the components of its entities");
    Check(!world.HasComponent<Health>(fast),
          "World Update: an entity outside the system is left alone");
}

void TestWorldEmptySignatureSystem() {
    ezse::World world;
    world.RegisterComponent<Health>();
    const ezse::Entity entity = world.CreateEntity();
    world.AddComponent(entity, Health{10});

    std::vector<int> numbers;
    std::vector<float> deltaTimes;
    LoggingSystem& logging =
        world.AddSystem<LoggingSystem>(ezse::SimulationGroup::Update, ezse::MakeSignature<>(), 7,
                                       numbers, deltaTimes);
    Check(logging.GetEntities().empty(),
          "World AddSystem: a later system with an empty signature gets no entities");

    world.Update(ezse::SystemPhase::Simulation, 0.1f);
    Check(numbers == std::vector<int>{7},
          "World Update: a system with an empty signature still runs");
}

void TestWorldPhasesAndGroupsEntities() {
    ezse::World world;
    world.RegisterComponent<Health>();
    PlainSystem& preUpdate = world.AddSystem<PlainSystem>(ezse::SimulationGroup::PreUpdate,
                                                          ezse::MakeSignature<Health>());
    PlainSystem& render = world.AddSystem<PlainSystem>(ezse::PresentationGroup::Render,
                                                       ezse::MakeSignature<Health>());

    const ezse::Entity entity = world.CreateEntity();
    world.AddComponent(entity, Health{10});
    Check(SystemHas(preUpdate, entity) && SystemHas(render, entity),
          "World phases and groups: an entity enters matching systems in every phase and group");

    world.DestroyEntity(entity);
    Check(!SystemHas(preUpdate, entity) && !SystemHas(render, entity),
          "World phases and groups: a destroyed entity leaves the systems in every phase and "
          "group");
}

void TestWorldUpdatePhases() {
    ezse::World world;
    std::vector<int> numbers;
    std::vector<float> deltaTimes;
    // Added mixed on purpose: the order within a phase is the order of adding.
    world.AddSystem<LoggingSystem>(ezse::PresentationGroup::Update, ezse::MakeSignature<>(), 10,
                                   numbers, deltaTimes);
    world.AddSystem<LoggingSystem>(ezse::SimulationGroup::Update, ezse::MakeSignature<>(), 1,
                                   numbers, deltaTimes);
    world.AddSystem<LoggingSystem>(ezse::PresentationGroup::Update, ezse::MakeSignature<>(), 20,
                                   numbers, deltaTimes);
    world.AddSystem<LoggingSystem>(ezse::SimulationGroup::Update, ezse::MakeSignature<>(), 2,
                                   numbers, deltaTimes);

    world.Update(ezse::SystemPhase::Simulation, 0.25f);
    Check(numbers == std::vector<int>{1, 2},
          "World Update phases: only the systems of the simulation phase run, in the order they "
          "were added");
    Check(deltaTimes == std::vector<float>{0.25f, 0.25f},
          "World Update phases: the systems get the delta time");

    numbers.clear();
    world.Update(ezse::SystemPhase::Presentation, 0.5f);
    Check(numbers == std::vector<int>{10, 20},
          "World Update phases: only the systems of the presentation phase run, in the order "
          "they were added");

    numbers.clear();
    world.Update(ezse::SystemPhase::Simulation, 0.25f);
    world.Update(ezse::SystemPhase::Simulation, 0.25f);
    Check(numbers == std::vector<int>{1, 2, 1, 2},
          "World Update phases: a phase can run more than once without the other phase");
}

void TestWorldUpdateGroups() {
    ezse::World world;
    std::vector<int> numbers;
    std::vector<float> deltaTimes;
    // Added mixed on purpose: the group sets the order, then the order of adding within a group.
    world.AddSystem<LoggingSystem>(ezse::SimulationGroup::Update, ezse::MakeSignature<>(), 3,
                                   numbers, deltaTimes);
    world.AddSystem<LoggingSystem>(ezse::SimulationGroup::PreUpdate, ezse::MakeSignature<>(), 1,
                                   numbers, deltaTimes);
    world.AddSystem<LoggingSystem>(ezse::SimulationGroup::Update, ezse::MakeSignature<>(), 4,
                                   numbers, deltaTimes);
    world.AddSystem<LoggingSystem>(ezse::SimulationGroup::PreUpdate, ezse::MakeSignature<>(), 2,
                                   numbers, deltaTimes);

    world.AddSystem<LoggingSystem>(ezse::PresentationGroup::Render, ezse::MakeSignature<>(), 30,
                                   numbers, deltaTimes);
    world.AddSystem<LoggingSystem>(ezse::PresentationGroup::PostUpdate, ezse::MakeSignature<>(), 20,
                                   numbers, deltaTimes);
    world.AddSystem<LoggingSystem>(ezse::PresentationGroup::Update, ezse::MakeSignature<>(), 10,
                                   numbers, deltaTimes);
    world.AddSystem<LoggingSystem>(ezse::PresentationGroup::Render, ezse::MakeSignature<>(), 31,
                                   numbers, deltaTimes);
    world.AddSystem<LoggingSystem>(ezse::PresentationGroup::Update, ezse::MakeSignature<>(), 11,
                                   numbers, deltaTimes);

    world.Update(ezse::SystemPhase::Simulation, 0.25f);
    Check(numbers == std::vector<int>{1, 2, 3, 4},
          "World Update groups: PreUpdate runs before Update, even when added later");

    numbers.clear();
    world.Update(ezse::SystemPhase::Presentation, 0.5f);
    Check(numbers == std::vector<int>{10, 11, 20, 30, 31},
          "World Update groups: Update, then PostUpdate, then Render; within a group in the "
          "order of adding");
}

void TestWorldAddQuery() {
    ezse::World world;
    world.RegisterComponent<Health>();
    world.RegisterComponent<Speed>();
    const ezse::Entity first = world.CreateEntity();
    const ezse::Entity destroyed = world.CreateEntity();
    const ezse::Entity fast = world.CreateEntity();
    world.AddComponent(first, Health{10});
    world.AddComponent(destroyed, Health{20});
    world.AddComponent(fast, Speed{2.0f});
    world.DestroyEntity(destroyed);

    const ezse::Query& query = world.AddQuery(ezse::MakeSignature<Health>());
    Check(QueryHas(query, first) && query.GetEntities().size() == 1,
          "World AddQuery: a new query gets the living entities it matches, and only those");

    const ezse::Entity later = world.CreateEntity();
    world.AddComponent(later, Health{30});
    Check(QueryHas(query, later), "World AddQuery: an entity that matches later enters the query");

    world.RemoveComponent<Health>(first);
    Check(!QueryHas(query, first),
          "World AddQuery: an entity that no longer matches leaves the query");

    world.DestroyEntity(later);
    Check(query.GetEntities().empty(), "World AddQuery: a destroyed entity leaves the query");
}

void TestWorldSharedQuery() {
    ezse::World world;
    world.RegisterComponent<Health>();
    world.RegisterComponent<Speed>();
    const ezse::Entity entity = world.CreateEntity();
    world.AddComponent(entity, Health{10});
    world.AddComponent(entity, Speed{2.0f});

    const ezse::Query& first = world.AddQuery(ezse::MakeSignature<Health>());
    const ezse::Query& second = world.AddQuery(ezse::MakeSignature<Health>());
    Check(&first == &second, "World AddQuery: the same signature gives the same query");
    Check(&world.AddQuery(ezse::MakeSignature<Health, Speed>()) != &first,
          "World AddQuery: another signature gives another query");

    PlainSystem& system = world.AddSystem<PlainSystem>(ezse::SimulationGroup::Update,
                                                       ezse::MakeSignature<Health>());
    PlainSystem& other = world.AddSystem<PlainSystem>(ezse::PresentationGroup::Update,
                                                      ezse::MakeSignature<Health>());
    Check(SameList(system.GetEntities(), first.GetEntities()),
          "World AddSystem: a system shares the query of a query added before it");
    Check(SameList(system.GetEntities(), other.GetEntities()),
          "World AddSystem: systems with the same signature share their query");

    PlainSystem& moving = world.AddSystem<PlainSystem>(ezse::SimulationGroup::Update,
                                                       ezse::MakeSignature<Speed>());
    const ezse::Query& speedQuery = world.AddQuery(ezse::MakeSignature<Speed>());
    Check(SameList(moving.GetEntities(), speedQuery.GetEntities()),
          "World AddQuery: a query shares the query of a system added before it");
    Check(speedQuery.GetEntities().size() == 1,
          "World AddQuery: a shared query does not get its entities twice");
}

void TestWorldEmptySignatureQuery() {
    ezse::World world;
    world.RegisterComponent<Health>();
    const ezse::Entity entity = world.CreateEntity();
    world.AddComponent(entity, Health{10});
    world.CreateEntity();

    const ezse::Query& query = world.AddQuery(ezse::MakeSignature<>());
    Check(query.GetEntities().empty(),
          "World AddQuery: an empty signature gets no entities, also not one without components");
}

// A resource with constructor arguments that cannot be copied, as the PhysicsScene will be: it
// must be built in place from the arguments of AddResource.
class NamedScene {
public:
    NamedScene(float cellSize, std::string name) : cellSize(cellSize), name(std::move(name)) {}
    NamedScene(const NamedScene&) = delete;
    NamedScene& operator=(const NamedScene&) = delete;

    float cellSize;
    std::string name;
};

// Writes "resource" to a log when it is destroyed.
struct LoggedResource {
    explicit LoggedResource(std::vector<std::string>& log) : log(log) {}
    ~LoggedResource() { log.push_back("resource"); }
    LoggedResource(const LoggedResource&) = delete;
    LoggedResource& operator=(const LoggedResource&) = delete;

    std::vector<std::string>& log;
};

// Keeps a reference to a resource, as systems will, and writes "system" to the log when it is
// destroyed; the resource must still be there then.
class ResourceUsingSystem : public ezse::System {
public:
    ResourceUsingSystem(LoggedResource& resource, std::vector<std::string>& log)
        : m_resource(resource), m_log(log) {}
    ~ResourceUsingSystem() override { m_log.push_back("system"); }

protected:
    void Update(ezse::World&, float) override {}

private:
    LoggedResource& m_resource;
    std::vector<std::string>& m_log;
};

void TestWorldResources() {
    // One object per type: what AddResource returns is what GetResource gives, and a change
    // through the reference stays.
    {
        ezse::World world;
        int& added = world.AddResource<int>(5);
        Check(world.GetResource<int>() == 5, "World resources: GetResource gives the added value");
        added = 7;
        Check(world.GetResource<int>() == 7,
              "World resources: a change through the reference stays");
        Check(&world.GetResource<int>() == &added,
              "World resources: GetResource gives the same object as AddResource");
    }

    // HasResource, and a second type with its own object.
    {
        ezse::World world;
        Check(!world.HasResource<int>(), "World resources: HasResource is false before adding");
        world.AddResource<int>(3);
        Check(world.HasResource<int>(), "World resources: HasResource is true after adding");
        Check(!world.HasResource<float>(), "World resources: another type is not there yet");
        world.AddResource<float>(1.5f);
        Check(world.GetResource<int>() == 3 && world.GetResource<float>() == 1.5f,
              "World resources: two types each keep their own object");
    }

    // The arguments are passed on to the constructor, also for a type that cannot be copied, and
    // a reference stays valid when more resources are added after it.
    {
        ezse::World world;
        NamedScene& scene = world.AddResource<NamedScene>(4.0f, std::string("physics"));
        Check(scene.cellSize == 4.0f && scene.name == "physics",
              "World resources: AddResource builds the object from its arguments");
        world.AddResource<int>(1);
        world.AddResource<float>(2.0f);
        world.AddResource<std::string>("more");
        Check(&world.GetResource<NamedScene>() == &scene && scene.name == "physics",
              "World resources: a reference stays valid when more resources are added");
    }

    // Each World has its own resources.
    {
        ezse::World first;
        ezse::World second;
        first.AddResource<int>(1);
        Check(!second.HasResource<int>(), "World resources: another World has its own resources");
    }

    // The systems are destroyed before the resources they keep references to.
    std::vector<std::string> log;
    {
        ezse::World world;
        LoggedResource& resource = world.AddResource<LoggedResource>(log);
        world.AddSystem<ResourceUsingSystem>(ezse::SimulationGroup::Update,
                                             ezse::MakeSignature<>(),
                                             resource,
                                             log);
    }
    Check(log == std::vector<std::string>{"system", "resource"},
          "World resources: the systems are destroyed before the resources");
}

} // namespace

int main() {
    TestCreateEntity();
    TestDestroyEntity();
    TestReuse();
    TestReuseTwice();
    TestGetLivingEntity();
    TestInvalidEntity();
    TestComponentAdd();
    TestComponentHas();
    TestComponentGetReference();
    TestComponentRemove();
    TestComponentRemoveLast();
    TestComponentRemoveOwningMemory();
    TestComponentAddAfterRemove();
    TestComponentOldEntity();
    TestComponentType();
    TestComponentEntityDestroyed();
    TestComponentManager();
    TestComponentManagerEntityDestroyed();
    TestSignature();
    TestEntitySetInsert();
    TestEntitySetRemove();
    TestEntitySetGetEntities();
    TestEntitySetOldEntity();
    TestMakeSignature();
    TestSystemManagerAdd();
    TestQueryManagerAddFind();
    TestQueryManagerSignatureChanged();
    TestQueryManagerOneQuery();
    TestQueryManagerEntityDestroyed();
    TestQueryManagerEmptySignature();
    TestWorldComponents();
    TestWorldSystems();
    TestWorldDestroyEntity();
    TestWorldReuse();
    TestWorldAddSystemLater();
    TestWorldUpdateOrder();
    TestWorldUpdateComponents();
    TestWorldEmptySignatureSystem();
    TestWorldPhasesAndGroupsEntities();
    TestWorldUpdatePhases();
    TestWorldUpdateGroups();
    TestWorldAddQuery();
    TestWorldSharedQuery();
    TestWorldEmptySignatureQuery();
    TestWorldResources();

    std::cout << failureCount << " check(s) failed\n";
    return failureCount == 0 ? 0 : 1;
}
