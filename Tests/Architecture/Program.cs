using LabPlus.ArchitectureTests;

internal static class Program
{
    private static int Main()
    {
        (string Name, Action Run)[] checks = [
            ("scanner follows signatures, attributes, generic arguments and constraints", ScannerChecks.SignaturesAndConstraints),
            ("scanner follows fully qualified calls through IL", ScannerChecks.FullyQualifiedIlCalls),
            ("cycles and unmapped components produce diagnostics", ScannerChecks.ComponentCyclesAndUnknownOwners)
        ];
        int failures = 0;
        foreach (var check in checks)
        {
            try { check.Run(); Console.WriteLine("PASS: " + check.Name); }
            catch (Exception error) { failures++; Console.Error.WriteLine($"FAIL: {check.Name}: {error.Message}"); }
        }
        try
        {
            var assembly = typeof(LabPlus.Game.GameLauncher).Assembly;
            var types = assembly.GetTypes();
            var dependencies = AssemblyDependencies.Read(types);
            var violations = ArchitectureRules.Validate(types, dependencies);
            if (violations.Count == 0)
                Console.WriteLine($"PASS: managed component boundaries and cycles ({types.Length} types, {dependencies.Count} resolved references).");
            else
            {
                failures++;
                Console.Error.WriteLine($"FAIL: managed architecture: {violations.Count} violations.");
                foreach (string violation in violations) Console.Error.WriteLine("  " + violation);
            }
        }
        catch (Exception error)
        {
            failures++;
            Console.Error.WriteLine("FAIL: assembly dependency scan: " + error);
        }
        Console.WriteLine($"Architecture checks: {(failures == 0 ? "passed" : "failed")}. No application window or game was started.");
        return failures == 0 ? 0 : 1;
    }
}
