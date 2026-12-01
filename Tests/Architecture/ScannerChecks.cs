using LabPlus.ArchitectureTests;

namespace LabPlus.ArchitectureTests
{
    internal static class ScannerChecks
    {
        internal static void SignaturesAndConstraints()
        {
            Type[] types = [typeof(Configuration.ArchitectureFixtures.SignatureSource), typeof(Configuration.ArchitectureFixtures.Constrained<>)];
            var dependencies = AssemblyDependencies.Read(types);
            Require(dependencies.Any(d => d.Target == typeof(Form) && d.Site == "field Windows"), "Nested generic/array field dependency was missed.");
            Require(dependencies.Any(d => d.Target == typeof(Control) && d.Site == "type constraint"), "Generic constraint dependency was missed.");
            Require(dependencies.Any(d => d.Target == typeof(MessageBox) && d.Site == "property attribute AttributeOnly"), "A UI type stored in a property attribute was missed.");
            Require(ArchitectureRules.Validate(types, dependencies).Any(failure => failure.Contains("UI framework", StringComparison.Ordinal) && failure.Contains("field Windows", StringComparison.Ordinal)),
                "A forbidden signature did not produce an actionable diagnostic.");
        }

        internal static void FullyQualifiedIlCalls()
        {
            Type[] types = [typeof(Configuration.ArchitectureFixtures.IlOnlySource)];
            var dependencies = AssemblyDependencies.Read(types);
            Require(dependencies.Any(d => d.Target == typeof(MessageBox) && d.Site.Contains("IL_", StringComparison.Ordinal)), "A fully qualified UI call was missed.");
            Require(ArchitectureRules.Validate(types, dependencies).Any(failure => failure.Contains("IlOnlySource.method ReachUi IL_", StringComparison.Ordinal)),
                "An IL-only dependency did not report its method and instruction offset.");

            Type[] presentation = [typeof(UI.ArchitectureFixtures.UiSource)];
            var presentationDependencies = AssemblyDependencies.Read(presentation);
            var failures = ArchitectureRules.Validate(presentation, presentationDependencies);
            Require(failures.Any(failure => failure.Contains("Presentation -> Hud.Memory", StringComparison.Ordinal)) &&
                failures.Any(failure => failure.Contains("Presentation -> Hud.Overlay", StringComparison.Ordinal)),
                "Presentation bypassed a runtime service and reached low-level HUD components.");
            Require(presentationDependencies.Any(dependency => dependency.Target == typeof(Hud.Models.ArchitectureFixtures.Catalog)) &&
                !failures.Any(failure => failure.Contains("Presentation -> Hud.Models", StringComparison.Ordinal)),
                "Presentation cannot use the shared HUD contract.");
        }

        internal static void ComponentCyclesAndUnknownOwners()
        {
            var cycles = ArchitectureRules.FindCycles([("Game", "Configuration"), ("Configuration", "Game"), ("Presentation", "Game")]);
            Require(cycles.Count == 1 && cycles[0].Contains("Configuration -> Game -> Configuration", StringComparison.Ordinal), "Component cycle detection failed.");
            Require(ArchitectureRules.FindCycles([("Presentation", "Game"), ("Game", "Configuration")]).Count == 0, "An acyclic graph was rejected.");
            Require(ArchitectureRules.Validate([typeof(Unmapped.ArchitectureFixture)], []).Single().Contains("Unmapped application type", StringComparison.Ordinal),
                "A new unmapped component bypassed the rules.");
        }

        private static void Require(bool condition, string message) { if (!condition) throw new InvalidOperationException(message); }
    }
}

// These types are scanned, never instantiated or called. They deliberately put
// forbidden references outside using directives to exercise the guard itself.
namespace LabPlus.Configuration.ArchitectureFixtures
{
    internal sealed class SignatureSource
    {
        internal Dictionary<string, List<Form[]>> Windows = new();
        [System.ComponentModel.TypeConverter(typeof(MessageBox))]
        internal int AttributeOnly => 0;
    }
    internal sealed class Constrained<T> where T : Control { }
    internal static class IlOnlySource
    {
        internal static void ReachUi() { global::System.Windows.Forms.MessageBox.Show("scanner fixture"); }
    }
}
namespace LabPlus.Unmapped
{
    internal sealed class ArchitectureFixture { }
}

namespace LabPlus.UI.ArchitectureFixtures
{
    internal static class UiSource
    {
        internal static void ReachHook() => global::LabPlus.Hud.Overlay.ArchitectureFixtures.Hook.Attach();
        internal static void ReadMemory() => global::LabPlus.Hud.Memory.ArchitectureFixtures.Reader.Read();
        internal static string CommandName() => global::LabPlus.Hud.Models.ArchitectureFixtures.Catalog.Name;
    }
}
namespace LabPlus.Hud.Overlay.ArchitectureFixtures
{
    internal static class Hook { internal static void Attach() { } }
}
namespace LabPlus.Hud.Memory.ArchitectureFixtures
{
    internal static class Reader { internal static void Read() { } }
}
namespace LabPlus.Hud.Models.ArchitectureFixtures
{
    internal static class Catalog { internal static readonly string Name = "fixture-command"; }
}
