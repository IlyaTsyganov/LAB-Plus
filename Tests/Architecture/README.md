# Managed architecture fixtures

Run with `dotnet run --project Tests/Architecture/Architecture.Tests.csproj --configuration Release`.
The fixtures inspect the compiled LABPlus assembly without creating an application
window or attaching to a game. There are no additional package dependencies.

`ArchitectureRules.cs` declares namespace ownership and allowed directions.
Configuration, Updates, HUD Models and Diagnostics are independent foundation
components. Game uses Configuration; HUD Memory uses Models/Diagnostics; Overlay
uses Memory/Models/Diagnostics; Runtime orchestrates Game and the HUD components.
Presentation composes Game, Configuration, Updates and HUD Runtime, and can use
shared HUD Models/Diagnostics. Direct Presentation calls to Memory/Overlay are
forbidden. Windows Forms and WebView2 references are
restricted to Presentation. New application namespaces need an explicit owner;
unnamespaced compiler-generated storage and anonymous types are excluded from
ownership, while their type arguments at call sites are still inspected.

The scanner reads base classes, interfaces, fields, generic arguments and
constraints, method signatures, attributes, locals, exception clauses and resolved
IL type/method/field tokens. It therefore sees aliases and fully qualified calls,
not just `using` directives. Component cycles are checked from those references.
Deliberately invalid fixture types verify the scanner and its failure messages.

These are static managed boundaries, not a proof of runtime behavior. Reflection
names in strings, dynamically generated native code and file/IPC protocols need
separate behavioral checks. An unsupported IL operand or indirect `calli`
signature fails the scan rather than silently bypassing validation. Native
header/module independence is checked by the native fixture suites.
