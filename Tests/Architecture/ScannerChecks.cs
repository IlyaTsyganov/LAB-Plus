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
