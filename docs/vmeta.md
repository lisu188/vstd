# Runtime reflection contract (API version 3)

`vmeta.h` and `vany.h` can be included directly. No prerequisite `vhash.h` include is required. Version 3 changes the layout of reflected objects. Rebuild all consumers and plugins together before sharing objects across a binary boundary.

## Values and references

Registered property types must be non-reference, copy-constructible values. Declare a string property as `std::string`, even when its C++ getter returns `const std::string&`. Reference-typed property descriptors and dynamic property declarations are rejected at compile time so a value-returning getter cannot accidentally create a dangling reference wrapper.

Reflection results own their values. A registered C++ method returning `T&` or `const T&` is exposed as a copied `T`; request `invoke_method<T>`, not `invoke_method<T&>`. Reference result requests and reference casts from temporary `std::any` objects are rejected at compile time.

Value and const-reference parameters accept owned arguments. Exact const-reference arguments can borrow the invocation payload. Converted arguments are retained by the invocation until the function returns. Mutable reference parameters require `std::ref(value)`; passing an ordinary value throws rather than silently mutating a copy. `std::cref` is supported for read-only references. Rvalue-reference parameters receive an invocation-owned value, not ownership of the caller's object. Argument and result values must be copy-constructible because the transport is `std::any`.

`std::any` is a pass-through erased payload for method arguments, results, and properties, not an automatically nested `any`. Exact value casts bypass converters. Borrowing `vstd::any_cast<T&>` is available only from an existing, exactly typed lvalue `std::any`; conversions return owned values.

## Registration and overloads

`V_METHOD` supports const/non-const member functions, void shorthand, and a variadic argument list. Dynamic methods accept copyable mutable callables and member pointers. Empty `V_META(Type, Base)` declarations are valid.

Named calls borrow the name and argument types for lookup and use a fixed-size argument array for the call. Built-in methods consume a span over that array. Existing custom descriptors implementing only `invoke(const std::vector<std::any>&)` still work through the default `invoke_span` adapter. Neither the array nor references into its payload survive the call.

Runtime signatures use the method name and normalized value types. Distinct value-type overloads are supported. Overloads differing only by reference or cv qualification are deliberately not separately dispatchable: duplicate registration in one metadata definition throws `std::invalid_argument`. Inherited and per-object overrides remain supported.

Names must be unique. `V_META_NAMED(Type, Base, "namespace::Type", ...)` supplies an explicit stable name without changing the C++ class name. Existing unique `V_META` names remain unchanged for serialization compatibility. Duplicate names fail explicitly. A rejected registration leaves the existing name and inheritance conversions intact and publishes no new conversions.

## Object identity, storage, and threading

Automatic shared-pointer conversions are registered in both directions for reflected inheritance edges. Conversion lookup can compose registered edges, including multi-level inheritance, independently of registration order. A direct conversion takes precedence over a composed path. Composed paths are cached until the next registration. Conversions execute after the registry lock is released. If an intermediate shared-pointer downcast rejects the current object, lookup retries without that intermediate type for this value only.

A registered conversion of a non-null shared pointer to an incompatible object type throws `std::bad_any_cast`. This also applies to elements of sets and maps. Validation completes before a reflected setter runs. An explicitly null pointer can still clear a compatible property. Direct `vstd::cast` retains its nullable result for callers probing a type.

Conversion registration and metadata name-index access are synchronized. Use `meta::find_type(name)` for a single lookup. It returns an empty pointer for an unknown name. `meta::index()` copies the complete index into an immutable snapshot for enumeration.

Each reflected hierarchy has one storage owner at its root. The first dynamic property or method allocates the maps. Access through a base or derived pointer sees the same dynamic state. Copying a reflected object copies its dynamic values and clones its dynamic method descriptors, including mutable lambda state. Captures and values that themselves contain shared pointers retain their normal C++ sharing semantics. Custom dynamic methods must implement `clone()` to opt into copying.

Use `meta::find_dynamic_property(name, object)` to check for a stored field. It returns an empty pointer for missing or solely class-declared properties, without evaluating getters or allocating dynamic storage. Ordinary `find_property` also searches the class hierarchy.

Property descriptors use the object supplied to `get` or `set`. A cached dynamic descriptor can be reused with a compatible receiver that has the same property name and value type. Missing properties throw `std::out_of_range` and mismatched property types throw `std::invalid_argument`. Descriptors do not retain the original object or its value.

Dynamic values are constructed before publication and replaced by swapping owned values. A copy-constructible value with a deleted assignment operator is valid. Failed construction preserves an existing value and leaves a new property absent. Arbitrary user setters supply their own exception guarantees.

All object-facing reflection operations reject null object pointers. Reflection does not serialize arbitrary object mutations: concurrent access to an individual object's dynamic maps, mutable callable state, or user data still requires caller synchronization.

## Pair hashing migration

The non-standard `std::hash` specializations for standard-library pair types have been removed. Supply `vstd::pair_hash` explicitly as the hasher of pair-keyed unordered containers. The conversion registry has its own local hasher.

## Validation

`vmeta_regressions` directly includes `vmeta.h` and instantiates its public API, including concurrency and compile-time rejection checks. `vmeta_allocations` guards static-only construction and layout, single-name type lookup, named and cached integer invocation, inherited metadata enumeration, and the cost of composed conversions compared with the same direct conversions. Existing `vmeta_tests` assertions remain active in Release builds. Run CMake/CTest in Debug and Release and run the regression executable separately with address/undefined and thread sanitizers.
