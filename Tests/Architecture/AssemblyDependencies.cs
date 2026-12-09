using System.Reflection;
using System.Reflection.Emit;

namespace LabPlus.ArchitectureTests;

internal sealed record Dependency(Type Source, Type Target, string Site);

// Inspect the compiled program, so aliases and fully qualified calls cannot hide
// dependencies. Nothing in the application is instantiated or executed.
internal static class AssemblyDependencies
{
    private const BindingFlags Declared = BindingFlags.Public | BindingFlags.NonPublic |
        BindingFlags.Instance | BindingFlags.Static | BindingFlags.DeclaredOnly;
    private static readonly Dictionary<ushort, OpCode> OpCodesByValue = typeof(OpCodes)
        .GetFields(BindingFlags.Public | BindingFlags.Static)
        .Where(field => field.FieldType == typeof(OpCode))
        .Select(field => (OpCode)field.GetValue(null)!)
        .GroupBy(op => unchecked((ushort)op.Value))
        .ToDictionary(group => group.Key, group => group.First());

    internal static IReadOnlyList<Dependency> Read(IEnumerable<Type> sources)
    {
        var result = new HashSet<Dependency>();
        foreach (Type source in sources)
        {
            void Add(Type? target, string site)
            {
                foreach (Type referenced in Expand(target)) result.Add(new(source, referenced, site));
            }

            Add(source.BaseType, "base type");
            foreach (Type implemented in source.GetInterfaces()) Add(implemented, "interface");
            foreach (Type argument in source.GetGenericArguments()) Add(argument, "type constraint");
            Attributes(source.GetCustomAttributesData(), Add, "type attribute");

            foreach (FieldInfo field in source.GetFields(Declared))
            {
                Add(field.FieldType, "field " + field.Name);
                Attributes(field.GetCustomAttributesData(), Add, "field attribute " + field.Name);
            }
            foreach (PropertyInfo property in source.GetProperties(Declared))
                Attributes(property.GetCustomAttributesData(), Add, "property attribute " + property.Name);
            foreach (EventInfo signal in source.GetEvents(Declared))
                Attributes(signal.GetCustomAttributesData(), Add, "event attribute " + signal.Name);
            foreach (MethodBase method in source.GetMethods(Declared).Cast<MethodBase>().Concat(source.GetConstructors(Declared)))
            {
                string site = "method " + method.Name;
                MemberSignature(method, Add, site);
                Attributes(method.GetCustomAttributesData(), Add, site + " attribute");
                MethodBody? body = method.GetMethodBody();
                if (body is null) continue;
                foreach (LocalVariableInfo local in body.LocalVariables) Add(local.LocalType, site + " local");
                foreach (ExceptionHandlingClause clause in body.ExceptionHandlingClauses)
                    if (clause.Flags == ExceptionHandlingClauseOptions.Clause) Add(clause.CatchType, site + " catch");
                ReadInstructions(method, body.GetILAsByteArray() ?? [], Add);
            }
        }
        return result.OrderBy(dependency => dependency.Source.FullName, StringComparer.Ordinal)
            .ThenBy(dependency => dependency.Site, StringComparer.Ordinal)
            .ThenBy(dependency => dependency.Target.FullName, StringComparer.Ordinal).ToArray();
    }

    private static IEnumerable<Type> Expand(Type? type)
    {
        var seen = new HashSet<Type>();
        return Walk(type);
        IEnumerable<Type> Walk(Type? current)
        {
            if (current is null || !seen.Add(current)) yield break;
            if (current.HasElementType)
            {
                foreach (Type element in Walk(current.GetElementType())) yield return element;
            }
            else if (current.IsGenericParameter)
            {
                foreach (Type constraint in current.GetGenericParameterConstraints())
                    foreach (Type referenced in Walk(constraint)) yield return referenced;
            }
            else if (current.IsFunctionPointer)
            {
                foreach (Type referenced in Walk(current.GetFunctionPointerReturnType())) yield return referenced;
                foreach (Type parameter in current.GetFunctionPointerParameterTypes())
                    foreach (Type referenced in Walk(parameter)) yield return referenced;
            }
            else
            {
                yield return current.IsGenericType ? current.GetGenericTypeDefinition() : current;
                foreach (Type argument in current.GetGenericArguments())
                    foreach (Type referenced in Walk(argument)) yield return referenced;
            }
        }
    }

    private static void MemberSignature(MethodBase method, Action<Type?, string> add, string site)
    {
        add(method.DeclaringType, site + " owner");
        if (method is MethodInfo info)
        {
            add(info.ReturnType, site + " return");
            Attributes(info.ReturnParameter.GetCustomAttributesData(), add, site + " return attribute");
            foreach (Type argument in info.GetGenericArguments()) add(argument, site + " generic argument");
        }
        foreach (ParameterInfo parameter in method.GetParameters())
        {
            add(parameter.ParameterType, site + " parameter " + parameter.Name);
            Attributes(parameter.GetCustomAttributesData(), add, site + " parameter attribute");
        }
    }

    private static void Attributes(IEnumerable<CustomAttributeData> attributes, Action<Type?, string> add, string site)
    {
        foreach (CustomAttributeData attribute in attributes)
        {
            add(attribute.AttributeType, site);
            foreach (CustomAttributeTypedArgument argument in attribute.ConstructorArguments) Argument(argument);
            foreach (CustomAttributeNamedArgument argument in attribute.NamedArguments) Argument(argument.TypedValue);
        }
        void Argument(CustomAttributeTypedArgument argument)
        {
            add(argument.ArgumentType, site);
            if (argument.Value is Type type) add(type, site);
            else if (argument.Value is IEnumerable<CustomAttributeTypedArgument> values)
                foreach (CustomAttributeTypedArgument value in values) Argument(value);
        }
    }

    private static void ReadInstructions(MethodBase method, byte[] bytes, Action<Type?, string> add)
    {
        Type[]? typeArguments = method.DeclaringType?.GetGenericArguments();
        Type[]? methodArguments = method.IsGenericMethod ? method.GetGenericArguments() : null;
        for (int position = 0; position < bytes.Length;)
        {
            int offset = position;
            ushort code = bytes[position++];
            if (code == 0xfe) code = (ushort)(0xfe00 | bytes[position++]);
            if (!OpCodesByValue.TryGetValue(code, out OpCode instruction))
                throw new InvalidOperationException($"Unknown IL opcode in {method.DeclaringType}.{method.Name} at IL_{offset:x4}.");
            string site = $"method {method.Name} IL_{offset:x4} {instruction.Name}";
            int size = OperandSize(instruction.OperandType, bytes, position);
            if (position + size > bytes.Length) throw new InvalidOperationException("Truncated IL: " + site);
            if (instruction.OperandType is OperandType.InlineField or OperandType.InlineMethod or OperandType.InlineTok or OperandType.InlineType)
            {
                int token = BitConverter.ToInt32(bytes, position);
                MemberInfo? member = method.Module.ResolveMember(token, typeArguments, methodArguments);
                switch (member)
                {
                    case Type type: add(type, site); break;
                    case MethodBase called: MemberSignature(called, add, site); break;
                    case FieldInfo field: add(field.DeclaringType, site); add(field.FieldType, site); break;
                    default: throw new InvalidOperationException("Unresolved metadata token: " + site);
                }
            }
            // calli signatures need a metadata signature decoder. Fail visibly
            // rather than claim coverage if a future module introduces them.
            else if (instruction.OperandType == OperandType.InlineSig)
                throw new NotSupportedException($"Architecture scanner needs calli signature support: {method.DeclaringType}.{site}");
            position += size;
        }
    }

    private static int OperandSize(OperandType operand, byte[] bytes, int position) => operand switch
    {
        OperandType.InlineNone => 0,
        OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
        OperandType.InlineVar => 2,
        OperandType.InlineI8 or OperandType.InlineR => 8,
        OperandType.InlineSwitch => checked(4 + BitConverter.ToInt32(bytes, position) * 4),
        OperandType.InlineBrTarget or OperandType.InlineField or OperandType.InlineI or OperandType.InlineMethod or
            OperandType.InlineSig or OperandType.InlineString or OperandType.InlineTok or OperandType.InlineType or OperandType.ShortInlineR => 4,
        _ => throw new NotSupportedException("Unsupported IL operand: " + operand)
    };
}
