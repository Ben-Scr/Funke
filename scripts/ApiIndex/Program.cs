// Writes Funke-ScriptCore.api.json: every public and protected type and member of the C# scripting API
// with its C# signature and XML doc summary. `funke api` searches this file, so it has to be complete
// (the XML doc file alone omits undocumented members) and must not need the editor or a compiler.
//
// usage: Funke-ApiIndex <Funke-ScriptCore.dll> <Funke-ScriptCore.xml | -> <output.json>

using System.Globalization;
using System.Reflection;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Xml.Linq;

namespace Funke.ApiIndex;

internal static class Program
{
    private const int k_FormatVersion = 1;
    private const BindingFlags k_Declared = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance
        | BindingFlags.Static | BindingFlags.DeclaredOnly;

    private static readonly JsonWriterOptions s_JsonOptions = new() { Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping };
    private static readonly NullabilityInfoContext s_Nullability = new();
    private static readonly Dictionary<string, XElement> s_Docs = new(StringComparer.Ordinal);
    private static readonly HashSet<Type> s_Indexed = new();

    private static readonly Dictionary<Type, string> s_Keywords = new()
    {
        [typeof(void)] = "void", [typeof(bool)] = "bool", [typeof(byte)] = "byte", [typeof(sbyte)] = "sbyte",
        [typeof(short)] = "short", [typeof(ushort)] = "ushort", [typeof(int)] = "int", [typeof(uint)] = "uint",
        [typeof(long)] = "long", [typeof(ulong)] = "ulong", [typeof(float)] = "float", [typeof(double)] = "double",
        [typeof(decimal)] = "decimal", [typeof(char)] = "char", [typeof(string)] = "string", [typeof(object)] = "object",
        [typeof(nint)] = "nint", [typeof(nuint)] = "nuint",
    };

    private static readonly Dictionary<string, string> s_Operators = new()
    {
        ["op_Addition"] = "+", ["op_Subtraction"] = "-", ["op_Multiply"] = "*", ["op_Division"] = "/", ["op_Modulus"] = "%",
        ["op_Equality"] = "==", ["op_Inequality"] = "!=", ["op_LessThan"] = "<", ["op_GreaterThan"] = ">",
        ["op_LessThanOrEqual"] = "<=", ["op_GreaterThanOrEqual"] = ">=", ["op_UnaryNegation"] = "-", ["op_UnaryPlus"] = "+",
        ["op_LogicalNot"] = "!", ["op_OnesComplement"] = "~", ["op_BitwiseAnd"] = "&", ["op_BitwiseOr"] = "|",
        ["op_ExclusiveOr"] = "^", ["op_LeftShift"] = "<<", ["op_RightShift"] = ">>", ["op_Increment"] = "++",
        ["op_Decrement"] = "--", ["op_True"] = "true", ["op_False"] = "false",
    };

    private static int Main(string[] args)
    {
        if (args.Length != 3)
        {
            Console.Error.WriteLine("usage: Funke-ApiIndex <Funke-ScriptCore.dll> <Funke-ScriptCore.xml | -> <output.json>");
            return 2;
        }

        try
        {
            // From bytes: the build output must stay replaceable while this runs.
            Assembly assembly = Assembly.Load(File.ReadAllBytes(args[0]));
            if (args[1] != "-" && File.Exists(args[1])) LoadDocs(args[1]);

            Type[] types;
            try { types = assembly.GetTypes(); }
            catch (ReflectionTypeLoadException exception) { types = exception.Types.Where(type => type != null).ToArray()!; }

            List<Type> visible = types.Where(IsIndexedType).OrderBy(DisplayFullName, StringComparer.Ordinal).ToList();
            foreach (Type type in visible) s_Indexed.Add(type);

            var text = new StringBuilder();
            text.Append("{\n");
            text.Append("\"formatVersion\": ").Append(k_FormatVersion).Append(",\n");
            text.Append("\"assembly\": ").Append(JsonSerializer.Serialize(assembly.GetName().Name)).Append(",\n");
            text.Append("\"version\": ").Append(JsonSerializer.Serialize(AssemblyVersion(assembly))).Append(",\n");
            text.Append("\"types\": [\n");
            for (int i = 0; i < visible.Count; ++i)
            {
                text.Append(WriteType(visible[i]));
                text.Append(i + 1 < visible.Count ? ",\n" : "\n");
            }
            text.Append("]\n}\n");

            string output = Path.GetFullPath(args[2]);
            Directory.CreateDirectory(Path.GetDirectoryName(output)!);
            string temporary = output + ".tmp-" + Environment.ProcessId;
            File.WriteAllText(temporary, text.ToString(), new UTF8Encoding(false));
            File.Move(temporary, output, true);
            return 0;
        }
        catch (Exception exception)
        {
            Console.Error.WriteLine("Funke-ApiIndex: " + exception);
            return 1;
        }
    }

    private static string AssemblyVersion(Assembly assembly)
    {
        foreach (CustomAttributeData attribute in assembly.GetCustomAttributesData())
        {
            if (attribute.AttributeType != typeof(AssemblyInformationalVersionAttribute)) continue;
            string version = attribute.ConstructorArguments[0].Value as string ?? "";
            // The +<commit> suffix would rewrite the index on every commit.
            int plus = version.IndexOf('+');
            return plus >= 0 ? version[..plus] : version;
        }
        return assembly.GetName().Version?.ToString() ?? "";
    }

    // ---- What is part of the scripting API ----

    private static bool IsIndexedType(Type type)
    {
        for (Type? current = type; current != null; current = current.DeclaringType)
        {
            bool visible = current.IsNested ? current.IsNestedPublic || current.IsNestedFamily || current.IsNestedFamORAssem : current.IsPublic;
            if (!visible || IsHidden(current) || current.Name.StartsWith('<') || current.Name == "InternalCalls") return false;
        }
        string scope = "." + (type.Namespace ?? "") + ".";
        return !scope.Contains(".Interop.") && !scope.Contains(".Internal.");
    }

    private static bool IsHidden(MemberInfo member)
    {
        foreach (CustomAttributeData attribute in member.GetCustomAttributesData())
        {
            string name = attribute.AttributeType.FullName ?? "";
            if (name == "System.Runtime.CompilerServices.CompilerGeneratedAttribute") return true;
            if (name == "System.ComponentModel.EditorBrowsableAttribute" && attribute.ConstructorArguments.Count == 1
                && Convert.ToInt32(attribute.ConstructorArguments[0].Value, CultureInfo.InvariantCulture) == 1) return true;
        }
        return false;
    }

    private static bool IsApiVisible(MethodBase? method) =>
        method != null && (method.IsPublic || method.IsFamily || method.IsFamilyOrAssembly);

    private static string Access(MethodBase method) =>
        method.IsPublic ? "public" : method.IsFamily ? "protected" : "protected internal";

    private static int AccessRank(MethodBase method) => method.IsPublic ? 2 : method.IsFamilyOrAssembly ? 1 : 0;

    private static string? Obsolete(MemberInfo member)
    {
        foreach (CustomAttributeData attribute in member.GetCustomAttributesData())
        {
            if (attribute.AttributeType != typeof(ObsoleteAttribute)) continue;
            string? message = attribute.ConstructorArguments.Count > 0 ? attribute.ConstructorArguments[0].Value as string : null;
            return string.IsNullOrWhiteSpace(message) ? "Obsolete." : message;
        }
        return null;
    }

    private static bool HasAttribute(IEnumerable<CustomAttributeData> attributes, string fullName) =>
        attributes.Any(attribute => attribute.AttributeType.FullName == fullName);

    // ---- Types ----

    private static string WriteType(Type type)
    {
        string kind = type.IsEnum ? "enum" : IsDelegate(type) ? "delegate" : type.IsInterface ? "interface"
            : type.IsValueType ? "struct" : "class";
        string docId = "T:" + DocTypeName(type);

        string header = Object(writer =>
        {
            writer.WriteString("name", DisplayName(type));
            writer.WriteString("fullName", DisplayFullName(type));
            writer.WriteString("namespace", type.Namespace ?? "");
            writer.WriteString("kind", kind);
            writer.WriteString("signature", TypeSignature(type, kind));
            if (type.BaseType != null && s_Indexed.Contains(Definition(type.BaseType)))
                writer.WriteString("base", DisplayFullName(Definition(type.BaseType)));
            WriteDocs(writer, docId, type, null);
            if (Obsolete(type) is { } obsolete) writer.WriteString("obsolete", obsolete);
        });

        List<string> members = kind switch
        {
            "enum" => EnumValues(type),
            "delegate" => new List<string>(),
            _ => Members(type),
        };

        var text = new StringBuilder(header, 0, header.Length - 1, header.Length + 64);
        text.Append(",\"members\":[");
        if (members.Count > 0) text.Append("\n ").AppendJoin(",\n ", members).Append('\n');
        text.Append("]}");
        return text.ToString();
    }

    private static bool IsDelegate(Type type) => typeof(Delegate).IsAssignableFrom(type.BaseType);

    private static Type Definition(Type type) => type.IsGenericType ? type.GetGenericTypeDefinition() : type;

    private static string TypeSignature(Type type, string kind)
    {
        var text = new StringBuilder();
        text.Append(type.IsNested && !type.IsNestedPublic ? "protected " : "public ");
        if (kind == "delegate")
        {
            MethodInfo invoke = type.GetMethod("Invoke")!;
            text.Append("delegate ").Append(ReturnType(invoke)).Append(' ').Append(DisplayName(type));
            text.Append('(').Append(Parameters(invoke.GetParameters(), false)).Append(')');
            return text.ToString();
        }
        if (kind == "enum")
        {
            if (HasAttribute(type.GetCustomAttributesData(), "System.FlagsAttribute")) text.Insert(0, "[Flags] ");
            text.Append("enum ").Append(DisplayName(type));
            Type underlying = Enum.GetUnderlyingType(type);
            if (underlying != typeof(int)) text.Append(" : ").Append(TypeName(underlying));
            return text.ToString();
        }

        if (kind == "class")
        {
            if (type.IsAbstract && type.IsSealed) text.Append("static ");
            else if (type.IsAbstract) text.Append("abstract ");
            else if (type.IsSealed) text.Append("sealed ");
        }
        else if (kind == "struct")
        {
            if (HasAttribute(type.GetCustomAttributesData(), "System.Runtime.CompilerServices.IsReadOnlyAttribute")) text.Append("readonly ");
            if (type.IsByRefLike) text.Append("ref ");
        }
        text.Append(kind).Append(' ').Append(DisplayName(type));

        var bases = new List<string>();
        if (kind == "class" && type.BaseType != null && type.BaseType != typeof(object)) bases.Add(TypeName(type.BaseType));
        HashSet<Type> inherited = new(type.BaseType?.GetInterfaces() ?? Type.EmptyTypes);
        Type[] interfaces = type.GetInterfaces();
        foreach (Type candidate in interfaces)
        {
            if (inherited.Contains(candidate) || !(candidate.IsPublic || candidate.IsNestedPublic)) continue;
            // An interface another listed interface already extends was not written in the source.
            if (interfaces.Any(other => other != candidate && !inherited.Contains(other) && other.GetInterfaces().Contains(candidate))) continue;
            bases.Add(TypeName(candidate));
        }
        if (bases.Count > 0) text.Append(" : ").AppendJoin(", ", bases);
        if (type.IsGenericTypeDefinition) text.Append(Constraints(type.GetGenericArguments()));
        return text.ToString();
    }

    private static List<string> EnumValues(Type type)
    {
        var values = new List<string>();
        foreach (FieldInfo field in type.GetFields(BindingFlags.Public | BindingFlags.Static))
        {
            object raw = field.GetRawConstantValue()!;
            values.Add(Object(writer =>
            {
                writer.WriteString("name", field.Name);
                writer.WriteString("kind", "value");
                writer.WriteString("signature", field.Name + " = " + Convert.ToString(raw, CultureInfo.InvariantCulture));
                WriteDocs(writer, "F:" + DocTypeName(type) + "." + field.Name, type, null);
                if (Obsolete(field) is { } obsolete) writer.WriteString("obsolete", obsolete);
            }));
        }
        return values;
    }

    // ---- Members ----

    private static List<string> Members(Type type)
    {
        var members = new List<string>();
        string owner = DocTypeName(type);

        foreach (ConstructorInfo constructor in type.GetConstructors(k_Declared).OrderBy(member => member.MetadataToken))
        {
            if (constructor.IsStatic || !IsApiVisible(constructor) || IsHidden(constructor) || (type.IsAbstract && type.IsSealed)) continue;
            string signature = Access(constructor) + " " + SimpleName(type) + "(" + Parameters(constructor.GetParameters(), false) + ")";
            string docId = "M:" + owner + ".#ctor" + DocParameters(constructor.GetParameters());
            members.Add(Member(SimpleName(type), "constructor", signature, docId, type, constructor, false));
        }

        foreach (FieldInfo field in type.GetFields(k_Declared).OrderBy(member => member.MetadataToken))
        {
            if (!(field.IsPublic || field.IsFamily || field.IsFamilyOrAssembly) || field.IsSpecialName || IsHidden(field)) continue;
            var signature = new StringBuilder(field.IsPublic ? "public " : field.IsFamily ? "protected " : "protected internal ");
            if (field.IsLiteral) signature.Append("const ");
            else
            {
                if (field.IsStatic) signature.Append("static ");
                if (field.IsInitOnly) signature.Append("readonly ");
            }
            signature.Append(TypeName(field.FieldType, Nullability(() => s_Nullability.Create(field)))).Append(' ').Append(field.Name);
            if (field.IsLiteral) signature.Append(" = ").Append(Literal(field.GetRawConstantValue(), field.FieldType));
            members.Add(Member(field.Name, "field", signature.ToString(), "F:" + owner + "." + field.Name, type, field, field.IsStatic));
        }

        foreach (PropertyInfo property in type.GetProperties(k_Declared).OrderBy(member => member.MetadataToken))
        {
            MethodInfo? getter = IsApiVisible(property.GetMethod) ? property.GetMethod : null;
            MethodInfo? setter = IsApiVisible(property.SetMethod) ? property.SetMethod : null;
            MethodInfo? lead = getter != null && (setter == null || AccessRank(getter) >= AccessRank(setter)) ? getter : setter;
            // An explicit interface implementation is private and has a dotted name.
            if (lead == null || IsHidden(property) || property.Name.Contains('.')) continue;

            ParameterInfo[] index = property.GetIndexParameters();
            var signature = new StringBuilder(Access(lead)).Append(' ').Append(MethodModifiers(lead));
            Type propertyType = property.PropertyType;
            if (propertyType.IsByRef) signature.Append("ref ");
            signature.Append(TypeName(propertyType, Nullability(() => s_Nullability.Create(property)))).Append(' ');
            signature.Append(index.Length > 0 ? "this[" + Parameters(index, false) + "]" : property.Name);
            signature.Append(" {");
            if (getter != null) signature.Append(AccessorPrefix(getter, lead)).Append(" get;");
            if (setter != null) signature.Append(AccessorPrefix(setter, lead)).Append(IsInitOnly(setter) ? " init;" : " set;");
            signature.Append(" }");

            string docId = "P:" + owner + "." + property.Name + (index.Length > 0 ? DocParameters(index) : "");
            members.Add(Member(index.Length > 0 ? "this[]" : property.Name, "property", signature.ToString(), docId, type, property, lead.IsStatic));
        }

        foreach (MethodInfo method in type.GetMethods(k_Declared).OrderBy(member => member.MetadataToken))
        {
            if (!IsApiVisible(method) || IsHidden(method) || method.Name.Contains('.') || method.Name.StartsWith('<')) continue;
            bool isOperator = method.IsSpecialName && method.Name.StartsWith("op_", StringComparison.Ordinal);
            if (method.IsSpecialName && !isOperator) continue;
            if (IsObjectOverride(method)) continue;

            ParameterInfo[] parameters = method.GetParameters();
            string generics = method.IsGenericMethodDefinition ? "``" + method.GetGenericArguments().Length : "";
            string docId = "M:" + owner + "." + method.Name + generics + DocParameters(parameters);
            var signature = new StringBuilder(Access(method)).Append(' ');
            string name;
            string kind;
            if (isOperator)
            {
                kind = "operator";
                signature.Append("static ");
                if (method.Name is "op_Implicit" or "op_Explicit")
                {
                    name = (method.Name == "op_Implicit" ? "implicit" : "explicit") + " operator " + ReturnType(method);
                    signature.Append(name);
                    docId += "~" + DocParameterType(method.ReturnType);
                }
                else
                {
                    name = "operator " + (s_Operators.TryGetValue(method.Name, out string? symbol) ? symbol : method.Name);
                    signature.Append(ReturnType(method)).Append(' ').Append(name);
                }
            }
            else
            {
                kind = "method";
                name = method.Name;
                signature.Append(MethodModifiers(method)).Append(ReturnType(method)).Append(' ').Append(name);
                if (method.IsGenericMethodDefinition)
                    signature.Append('<').AppendJoin(", ", method.GetGenericArguments().Select(argument => argument.Name)).Append('>');
            }
            bool extension = HasAttribute(method.GetCustomAttributesData(), "System.Runtime.CompilerServices.ExtensionAttribute");
            signature.Append('(').Append(Parameters(parameters, extension)).Append(')');
            if (method.IsGenericMethodDefinition) signature.Append(Constraints(method.GetGenericArguments()));
            members.Add(Member(name, kind, signature.ToString(), docId, type, method, method.IsStatic));
        }

        foreach (EventInfo @event in type.GetEvents(k_Declared).OrderBy(member => member.MetadataToken))
        {
            MethodInfo? add = @event.AddMethod;
            if (!IsApiVisible(add) || IsHidden(@event) || @event.Name.Contains('.')) continue;
            string signature = Access(add!) + " " + MethodModifiers(add!) + "event "
                + TypeName(@event.EventHandlerType!, Nullability(() => s_Nullability.Create(@event))) + " " + @event.Name;
            members.Add(Member(@event.Name, "event", signature, "E:" + owner + "." + @event.Name, type, @event, add!.IsStatic));
        }

        return members;
    }

    private static string Member(string name, string kind, string signature, string docId, Type owner, MemberInfo member, bool isStatic)
    {
        return Object(writer =>
        {
            writer.WriteString("name", name);
            writer.WriteString("kind", kind);
            writer.WriteString("signature", signature);
            if (isStatic) writer.WriteBoolean("static", true);
            WriteDocs(writer, docId, owner, member as MethodBase);
            if (Obsolete(member) is { } obsolete) writer.WriteString("obsolete", obsolete);
        });
    }

    private static bool IsObjectOverride(MethodInfo method)
    {
        if (!method.IsVirtual || (method.Attributes & MethodAttributes.NewSlot) != 0) return false;
        return method.GetBaseDefinition().DeclaringType == typeof(object) || method.GetBaseDefinition().DeclaringType == typeof(ValueType);
    }

    private static bool IsInitOnly(MethodInfo setter) =>
        setter.ReturnParameter.GetRequiredCustomModifiers().Any(modifier => modifier.FullName == "System.Runtime.CompilerServices.IsExternalInit");

    private static string AccessorPrefix(MethodInfo accessor, MethodInfo lead) =>
        AccessRank(accessor) < AccessRank(lead) ? " " + Access(accessor) : "";

    private static string MethodModifiers(MethodInfo method)
    {
        if (method.IsStatic) return "static ";
        if (method.DeclaringType!.IsInterface) return "";
        if (method.IsAbstract) return "abstract ";
        if (!method.IsVirtual) return "";
        bool overrides = (method.Attributes & MethodAttributes.NewSlot) == 0;
        if (overrides) return method.IsFinal ? "sealed override " : "override ";
        // Final + NewSlot is how a non-virtual interface implementation is encoded.
        return method.IsFinal ? "" : "virtual ";
    }

    private static string ReturnType(MethodInfo method)
    {
        NullabilityInfo? nullability = Nullability(() => s_Nullability.Create(method.ReturnParameter));
        return (method.ReturnType.IsByRef ? "ref " : "") + TypeName(method.ReturnType, nullability);
    }

    private static string Parameters(ParameterInfo[] parameters, bool extension)
    {
        var parts = new List<string>(parameters.Length);
        for (int i = 0; i < parameters.Length; ++i)
        {
            ParameterInfo parameter = parameters[i];
            var text = new StringBuilder();
            if (extension && i == 0) text.Append("this ");
            if (HasAttribute(parameter.GetCustomAttributesData(), "System.ParamArrayAttribute")
                || HasAttribute(parameter.GetCustomAttributesData(), "System.Runtime.CompilerServices.ParamCollectionAttribute")) text.Append("params ");
            if (parameter.ParameterType.IsByRef) text.Append(parameter.IsOut ? "out " : parameter.IsIn ? "in " : "ref ");
            text.Append(TypeName(parameter.ParameterType, Nullability(() => s_Nullability.Create(parameter))));
            text.Append(' ').Append(parameter.Name);
            if (parameter.HasDefaultValue)
            {
                object? value;
                try { value = parameter.RawDefaultValue; }
                catch (FormatException) { value = DBNull.Value; }
                text.Append(" = ").Append(value is DBNull ? "default" : Literal(value, parameter.ParameterType));
            }
            parts.Add(text.ToString());
        }
        return string.Join(", ", parts);
    }

    private static string Constraints(Type[] genericParameters)
    {
        var text = new StringBuilder();
        foreach (Type parameter in genericParameters)
        {
            if (!parameter.IsGenericParameter) continue;
            var parts = new List<string>();
            GenericParameterAttributes attributes = parameter.GenericParameterAttributes;
            bool isStruct = (attributes & GenericParameterAttributes.NotNullableValueTypeConstraint) != 0;
            if (HasAttribute(parameter.GetCustomAttributesData(), "System.Runtime.CompilerServices.IsUnmanagedAttribute")) parts.Add("unmanaged");
            else if (isStruct) parts.Add("struct");
            else if ((attributes & GenericParameterAttributes.ReferenceTypeConstraint) != 0) parts.Add("class");
            foreach (Type constraint in parameter.GetGenericParameterConstraints())
            {
                if (constraint != typeof(ValueType)) parts.Add(TypeName(constraint));
            }
            if (!isStruct && (attributes & GenericParameterAttributes.DefaultConstructorConstraint) != 0) parts.Add("new()");
            if (parts.Count > 0) text.Append(" where ").Append(parameter.Name).Append(" : ").AppendJoin(", ", parts);
        }
        return text.ToString();
    }

    private static string Literal(object? value, Type type)
    {
        Type target = type.IsByRef ? type.GetElementType()! : type;
        target = System.Nullable.GetUnderlyingType(target) ?? target;
        if (value == null) return target.IsValueType && System.Nullable.GetUnderlyingType(type) == null ? "default" : "null";
        if (target.IsEnum)
        {
            foreach (FieldInfo field in target.GetFields(BindingFlags.Public | BindingFlags.Static))
            {
                if (Equals(field.GetRawConstantValue(), value)) return TypeName(target) + "." + field.Name;
            }
            return "(" + TypeName(target) + ")" + Convert.ToString(value, CultureInfo.InvariantCulture);
        }
        return value switch
        {
            string text => JsonSerializer.Serialize(text, new JsonSerializerOptions { Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping }),
            bool flag => flag ? "true" : "false",
            char character => "'" + character + "'",
            float number => float.IsPositiveInfinity(number) ? "float.PositiveInfinity" : float.IsNegativeInfinity(number) ? "float.NegativeInfinity"
                : float.IsNaN(number) ? "float.NaN" : number == float.MaxValue ? "float.MaxValue" : number == float.MinValue ? "float.MinValue"
                : number.ToString("R", CultureInfo.InvariantCulture) + "f",
            double number => double.IsPositiveInfinity(number) ? "double.PositiveInfinity" : double.IsNegativeInfinity(number) ? "double.NegativeInfinity"
                : double.IsNaN(number) ? "double.NaN" : number.ToString("R", CultureInfo.InvariantCulture),
            int number when number == int.MaxValue => "int.MaxValue",
            int number when number == int.MinValue => "int.MinValue",
            _ => Convert.ToString(value, CultureInfo.InvariantCulture) ?? "default",
        };
    }

    // ---- C# type names ----

    private static NullabilityInfo? Nullability(Func<NullabilityInfo> create)
    {
        // Function pointers and some generic shapes are not supported by NullabilityInfoContext.
        try { return create(); }
        catch (Exception) { return null; }
    }

    private static string TypeName(Type type, NullabilityInfo? nullability = null)
    {
        if (type.IsByRef) return TypeName(type.GetElementType()!, nullability?.ElementType ?? nullability);
        if (type.IsPointer) return TypeName(type.GetElementType()!) + "*";
        if (type.IsFunctionPointer)
        {
            IEnumerable<string> parts = type.GetFunctionPointerParameterTypes().Append(type.GetFunctionPointerReturnType()).Select(part => TypeName(part));
            return (type.IsUnmanagedFunctionPointer ? "delegate* unmanaged<" : "delegate*<") + string.Join(", ", parts) + ">";
        }

        string name;
        if (type.IsArray)
        {
            name = TypeName(type.GetElementType()!, nullability?.ElementType) + "[" + new string(',', type.GetArrayRank() - 1) + "]";
        }
        else if (type.IsGenericParameter)
        {
            name = type.Name;
        }
        else if (System.Nullable.GetUnderlyingType(type) is { } underlying)
        {
            return TypeName(underlying) + "?";
        }
        else if (s_Keywords.TryGetValue(type, out string? keyword))
        {
            name = keyword;
        }
        else if (type.IsGenericType)
        {
            Type[] arguments = type.GetGenericArguments();
            NullabilityInfo[]? argumentNullability = nullability?.GenericTypeArguments;
            if (argumentNullability != null && argumentNullability.Length != arguments.Length) argumentNullability = null;
            if (type.FullName?.StartsWith("System.ValueTuple`", StringComparison.Ordinal) == true)
            {
                name = "(" + string.Join(", ", arguments.Select((argument, i) => TypeName(argument, argumentNullability?[i]))) + ")";
            }
            else
            {
                // Each type in a nesting chain owns a slice of the flattened argument list.
                var chain = new List<Type>();
                for (Type? current = type; current != null; current = current.DeclaringType) chain.Insert(0, current);
                var parts = new List<string>();
                int consumed = 0;
                foreach (Type link in chain)
                {
                    int arity = link.GetGenericArguments().Length;
                    string part = StripArity(link.Name);
                    if (arity > consumed)
                    {
                        part += "<" + string.Join(", ", Enumerable.Range(consumed, arity - consumed)
                            .Select(i => TypeName(arguments[i], argumentNullability?[i]))) + ">";
                        consumed = arity;
                    }
                    parts.Add(part);
                }
                name = string.Join(".", parts);
            }
        }
        else
        {
            name = type.IsNested ? TypeName(type.DeclaringType!) + "." + type.Name : type.Name;
        }

        bool nullable = nullability != null && !type.IsValueType
            && (nullability.ReadState == NullabilityState.Nullable || nullability.WriteState == NullabilityState.Nullable);
        return nullable ? name + "?" : name;
    }

    private static string StripArity(string name)
    {
        int tick = name.IndexOf('`');
        return tick >= 0 ? name[..tick] : name;
    }

    // `NativeList<T>`: the type's own name with its own generic parameters.
    private static string SimpleName(Type type) => StripArity(type.Name);

    private static string DisplayName(Type type) => TypeName(type);

    private static string DisplayFullName(Type type) =>
        string.IsNullOrEmpty(type.Namespace) ? DisplayName(type) : type.Namespace + "." + DisplayName(type);

    // ---- XML documentation ----

    private static void LoadDocs(string path)
    {
        XDocument document = XDocument.Load(path, LoadOptions.PreserveWhitespace);
        foreach (XElement member in document.Descendants("member"))
        {
            string? name = member.Attribute("name")?.Value;
            if (name != null) s_Docs[name] = member;
        }
    }

    private static string DocTypeName(Type type) => (Definition(type).FullName ?? type.Name).Replace('+', '.');

    private static string DocParameters(ParameterInfo[] parameters) =>
        parameters.Length == 0 ? "" : "(" + string.Join(",", parameters.Select(parameter => DocParameterType(parameter.ParameterType))) + ")";

    private static string DocParameterType(Type type)
    {
        if (type.IsByRef) return DocParameterType(type.GetElementType()!) + "@";
        if (type.IsPointer) return DocParameterType(type.GetElementType()!) + "*";
        if (type.IsArray)
        {
            int rank = type.GetArrayRank();
            return DocParameterType(type.GetElementType()!) + (rank == 1 ? "[]" : "[" + string.Join(",", Enumerable.Repeat("0:", rank)) + "]");
        }
        if (type.IsGenericParameter) return (type.DeclaringMethod != null ? "``" : "`") + type.GenericParameterPosition;
        if (!type.IsGenericType) return (type.FullName ?? type.Name).Replace('+', '.');

        Type[] arguments = type.GetGenericArguments();
        var chain = new List<Type>();
        for (Type? current = type; current != null; current = current.DeclaringType) chain.Insert(0, current);
        var text = new StringBuilder(type.Namespace ?? "");
        int consumed = 0;
        foreach (Type link in chain)
        {
            if (text.Length > 0) text.Append('.');
            text.Append(StripArity(link.Name));
            int arity = link.GetGenericArguments().Length;
            if (arity > consumed)
            {
                text.Append('{').AppendJoin(",", Enumerable.Range(consumed, arity - consumed).Select(i => DocParameterType(arguments[i]))).Append('}');
                consumed = arity;
            }
        }
        return text.ToString();
    }

    private static XElement? FindDocs(string docId, Type owner)
    {
        if (!s_Docs.TryGetValue(docId, out XElement? docs)) return null;
        XElement? inherit = docs.Element("inheritdoc");
        if (inherit == null || docs.Element("summary") != null) return docs;

        if (inherit.Attribute("cref")?.Value is { } cref) return s_Docs.GetValueOrDefault(cref);
        // Same member on a base type or interface: swap the owner part of the id.
        string prefix = docId[..2] + DocTypeName(owner);
        string rest = docId[prefix.Length..];
        IEnumerable<Type> ancestors = owner.GetInterfaces();
        for (Type? current = owner.BaseType; current != null; current = current.BaseType) ancestors = ancestors.Append(current);
        foreach (Type ancestor in ancestors)
        {
            if (s_Docs.TryGetValue(docId[..2] + DocTypeName(ancestor) + rest, out XElement? inherited) && inherited.Element("summary") != null)
                return inherited;
        }
        return null;
    }

    private static void WriteDocs(Utf8JsonWriter writer, string docId, Type owner, MethodBase? method)
    {
        XElement? docs = FindDocs(docId, owner);
        if (docs == null) return;
        WriteText(writer, "summary", docs.Element("summary"));
        WriteText(writer, "remarks", docs.Element("remarks"));
        WriteText(writer, "returns", docs.Element("returns"));

        if (method == null) return;
        List<XElement> parameters = docs.Elements("param").Where(parameter => Flatten(parameter).Length > 0).ToList();
        if (parameters.Count == 0) return;
        writer.WriteStartObject("params");
        foreach (XElement parameter in parameters) writer.WriteString(parameter.Attribute("name")?.Value ?? "", Flatten(parameter));
        writer.WriteEndObject();
    }

    private static void WriteText(Utf8JsonWriter writer, string name, XElement? element)
    {
        if (element == null) return;
        string text = Flatten(element);
        if (text.Length > 0) writer.WriteString(name, text);
    }

    private static string Flatten(XElement element)
    {
        var text = new StringBuilder();
        AppendText(text, element);
        // Doc comments wrap; the index wants one line.
        var collapsed = new StringBuilder(text.Length);
        bool space = false;
        foreach (char character in text.ToString())
        {
            if (char.IsWhiteSpace(character)) { space = collapsed.Length > 0; continue; }
            if (space) collapsed.Append(' ');
            space = false;
            collapsed.Append(character);
        }
        return collapsed.ToString();
    }

    private static void AppendText(StringBuilder text, XElement element)
    {
        foreach (XNode node in element.Nodes())
        {
            if (node is XText literal) { text.Append(literal.Value); continue; }
            if (node is not XElement child) continue;
            switch (child.Name.LocalName)
            {
                case "see":
                case "seealso":
                    if (!child.IsEmpty && child.Value.Length > 0) text.Append(child.Value);
                    else if (child.Attribute("cref")?.Value is { } cref) text.Append(ShortReference(cref));
                    else if (child.Attribute("langword")?.Value is { } word) text.Append(word);
                    else if (child.Attribute("href")?.Value is { } link) text.Append(link);
                    break;
                case "paramref":
                case "typeparamref":
                    text.Append(child.Attribute("name")?.Value);
                    break;
                case "para":
                case "br":
                    text.Append(' ');
                    AppendText(text, child);
                    text.Append(' ');
                    break;
                default:
                    AppendText(text, child);
                    break;
            }
        }
    }

    // "M:Funke.Entity.Create(System.String)" -> "Entity.Create", "T:Funke.Transform2D" -> "Transform2D".
    private static string ShortReference(string cref)
    {
        bool isType = cref.StartsWith("T:", StringComparison.Ordinal);
        string name = cref.Length > 2 && cref[1] == ':' ? cref[2..] : cref;
        int parenthesis = name.IndexOf('(');
        if (parenthesis >= 0) name = name[..parenthesis];
        string[] parts = name.Split('.').Select(StripArity).ToArray();
        if (parts.Length == 0) return name;
        string last = parts[^1] == "#ctor" && parts.Length > 1 ? parts[^2] : parts[^1];
        return isType || parts.Length < 2 || parts[^1] == "#ctor" ? last : parts[^2] + "." + last;
    }

    // ---- JSON ----

    private static string Object(Action<Utf8JsonWriter> write)
    {
        using var stream = new MemoryStream();
        using (var writer = new Utf8JsonWriter(stream, s_JsonOptions))
        {
            writer.WriteStartObject();
            write(writer);
            writer.WriteEndObject();
        }
        return Encoding.UTF8.GetString(stream.ToArray());
    }
}
