using System;
using System.Globalization;

namespace deren.runtime {
    internal static class project_look {
        internal static string number(float value) => value.ToString("R", CultureInfo.InvariantCulture);
        internal static string vector(vector_3 value) => $"{number(value.x)}, {number(value.y)}, {number(value.z)}";

        internal static bool try_number(string text, float min, float max, out float value) =>
            float.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out value) &&
            float.IsFinite(value) && value >= min && value <= max;

        internal static bool try_vector(string text, float min, float max, out vector_3 value) {
            value = default;
            var fields = text.Split(',');
            return fields.Length == 3 &&
                   try_number(fields[0], min, max, out value.x) &&
                   try_number(fields[1], min, max, out value.y) &&
                   try_number(fields[2], min, max, out value.z);
        }
    }
}
