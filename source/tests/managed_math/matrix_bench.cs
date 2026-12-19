using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Numerics;
using System.Runtime.InteropServices;
using System.Text;
using deren;

internal static class matrix_bench {
    private static double sink;
    private static int input_index;

    private static Matrix4x4 to_sn(matrix_4x4 value) => new(
        value.m00, value.m01, value.m02, value.m03,
        value.m10, value.m11, value.m12, value.m13,
        value.m20, value.m21, value.m22, value.m23,
        value.m30, value.m31, value.m32, value.m33);

    private static matrix_4x4 from_sn(Matrix4x4 value) => new(
        value.M11, value.M12, value.M13, value.M14,
        value.M21, value.M22, value.M23, value.M24,
        value.M31, value.M32, value.M33, value.M34,
        value.M41, value.M42, value.M43, value.M44);

    private static double elapsed_ns(long start) =>
        (Stopwatch.GetTimestamp() - start) * 1_000_000_000.0 / Stopwatch.Frequency;

    private static (double best, double median, double min, double max, int iterations) measure(Action action) {
        const double warmup_ns = 250_000_000.0;
        const double calibration_ns = 10_000_000.0;
        const double target_round_ns = 30_000_000.0;
        const int minimum_iterations = 1_000;
        const int maximum_iterations = 8_000_000;

        var warmup_start = Stopwatch.GetTimestamp();
        while (elapsed_ns(warmup_start) < warmup_ns) {
            for (var warmup = 0; warmup < 1000; ++warmup) { action(); }
        }
        var calibration_start = Stopwatch.GetTimestamp();
        var calibration_iterations = 0;
        while (elapsed_ns(calibration_start) < calibration_ns) {
            for (var warmup = 0; warmup < 100; ++warmup) { action(); }
            calibration_iterations += 100;
        }
        var elapsed_per_call = elapsed_ns(calibration_start) / calibration_iterations;
        var iterations = elapsed_per_call > 0.0
            ? (int)Math.Clamp(target_round_ns / elapsed_per_call, minimum_iterations, maximum_iterations)
            : maximum_iterations;
        var trials = new double[5];
        for (var trial = 0; trial < 5; ++trial) {
            var start = Stopwatch.GetTimestamp();
            for (var iteration = 0; iteration < iterations; ++iteration) { action(); }
            trials[trial] = elapsed_ns(start) / iterations;
        }
        Array.Sort(trials);
        return (trials[0], trials[2], trials[0], trials[4], iterations);
    }

    private static double allocated_per_call(Action action, int iterations) {
        // The warm-up in measure already brought this action's JIT state to steady state.
        var before = GC.GetAllocatedBytesForCurrentThread();
        for (var iteration = 0; iteration < iterations; ++iteration) { action(); }
        var after = GC.GetAllocatedBytesForCurrentThread();
        return (after - before) / (double)iterations;
    }

    public static void run(string? path) {
        var ma = new matrix_4x4[8];
        var mb = new matrix_4x4[8];
        var sma = new Matrix4x4[8];
        var smb = new Matrix4x4[8];
        var points = new vector_3[8];
        var spoints = new Vector3[8];
        var positions = new vector_3[8];
        var rotations = new quaternion[8];
        var scales = new vector_3[8];
        var sn_rotations = new Quaternion[8];
        for (var index = 0; index < ma.Length; ++index) {
            var position = new vector_3(12.5f + index * 1.75f, -7.25f - index * 0.5f, 3.75f + index);
            var angles = new vector_3(23f + index * 11f, -41f + index * 7f, 17f - index * 5f);
            var scale = new vector_3(
                (index % 2 == 0 ? 1.7f : -1.7f) + index * 0.11f,
                (index % 3 == 0 ? -2.3f : 2.3f) + index * 0.07f,
                0.65f + index * 0.13f);
            positions[index] = position;
            rotations[index] = quaternion.euler(angles);
            scales[index] = scale;
            sn_rotations[index] = new Quaternion(rotations[index].x, rotations[index].y,
                                                 rotations[index].z, rotations[index].w);
            ma[index] = matrix_4x4.trs(positions[index], rotations[index], scales[index]);
            mb[index] = matrix_4x4.trs(
                new vector_3(-4f + index * 2.2f, 8f - index * 1.3f, 2f + index * 0.7f),
                quaternion.angle_axis(37f + index * 9f, index % 2 == 0 ? vector_3.up : vector_3.right),
                new vector_3(0.8f + index * 0.1f, 1.4f + index * 0.09f, 2.2f - index * 0.06f));
            sma[index] = to_sn(ma[index]);
            smb[index] = to_sn(mb[index]);
            points[index] = new vector_3(3.5f + index * 0.75f, -2.25f - index * 0.45f, 6.75f + index * 0.5f);
            spoints[index] = new Vector3(points[index].x, points[index].y, points[index].z);
        }

        var lines = new List<string> {
            "matrix_4x4 benchmark (Release; time-based warmup 250ms; 5 rounds of >=30ms each)",
            "tiered_env=" + (Environment.GetEnvironmentVariable("DOTNET_TieredCompilation") ?? "unset"),
            "tiered_pgo_env=" + (Environment.GetEnvironmentVariable("DOTNET_TieredPGO") ?? "unset"),
            "runtime=" + RuntimeInformation.FrameworkDescription,
            "size_bytes=" + Marshal.SizeOf<matrix_4x4>(),
            "side,case,best_ns,median_ns,min_ns,max_ns,alloc_bytes,iterations",
        };
        void row(string name, Action? sn, Action? deren) {
            if (sn != null) {
                var result = measure(sn);
                var allocation = allocated_per_call(sn, 10000);
                lines.Add(string.Create(CultureInfo.InvariantCulture,
                    $"system_numerics,{name},{result.best:F2},{result.median:F2},{result.min:F2},{result.max:F2},{allocation:F3},{result.iterations}"));
            }
            if (deren != null) {
                var result = measure(deren);
                var allocation = allocated_per_call(deren, 10000);
                lines.Add(string.Create(CultureInfo.InvariantCulture,
                    $"deren,{name},{result.best:F2},{result.median:F2},{result.min:F2},{result.max:F2},{allocation:F3},{result.iterations}"));
            }
        }

        row("matrix_multiplication", () => {
            var index = input_index++ & 7;
            var value = sma[index] * smb[index];
            sink += value.M11 + value.M22 + value.M33 + value.M44 + value.M41 + value.M42 + value.M43;
        }, () => {
            var index = input_index++ & 7;
            var value = ma[index] * mb[index];
            sink += value.m00 + value.m11 + value.m22 + value.m33 + value.m30 + value.m31 + value.m32;
        });
        row("trs_construction", () => {
            var index = input_index++ & 7;
            var value = Matrix4x4.CreateScale(scales[index].x, scales[index].y, scales[index].z) *
                        Matrix4x4.CreateFromQuaternion(sn_rotations[index]) *
                        Matrix4x4.CreateTranslation(positions[index].x, positions[index].y,
                                                    positions[index].z);
            sink += value.M11 + value.M22 + value.M33 + value.M41 + value.M42 + value.M43;
        }, () => {
            var index = input_index++ & 7;
            var value = matrix_4x4.trs(positions[index], rotations[index], scales[index]);
            sink += value.m00 + value.m11 + value.m22 + value.m30 + value.m31 + value.m32;
        });
        row("transform_point", () => {
            var index = input_index++ & 7;
            var value = Vector3.Transform(spoints[index], sma[index]);
            sink += value.X + value.Y + value.Z;
        }, () => {
            var index = input_index++ & 7;
            var value = ma[index].transform_point(points[index]);
            sink += value.x + value.y + value.z;
        });
        row("transform_vector", () => {
            var index = input_index++ & 7;
            var value = Vector3.TransformNormal(spoints[index], sma[index]);
            sink += value.X + value.Y + value.Z;
        }, () => {
            var index = input_index++ & 7;
            var value = ma[index].transform_vector(points[index]);
            sink += value.x + value.y + value.z;
        });
        row("transpose", () => {
            var index = input_index++ & 7;
            var value = Matrix4x4.Transpose(sma[index]);
            sink += value.M11 + value.M12 + value.M21 + value.M44;
        }, () => {
            var index = input_index++ & 7;
            var value = ma[index].transposed;
            sink += value.m00 + value.m01 + value.m10 + value.m33;
        });
        row("determinant", () => {
            var index = input_index++ & 7;
            sink += sma[index].GetDeterminant();
        }, () => {
            var index = input_index++ & 7;
            sink += ma[index].determinant;
        });
        row("inverse", () => {
            var index = input_index++ & 7;
            if (Matrix4x4.Invert(sma[index], out var value)) { sink += value.M11 + value.M44 + value.M41; }
        }, () => {
            var index = input_index++ & 7;
            if (ma[index].try_inverse(out var value)) { sink += value.m00 + value.m33 + value.m30; }
        });
        row("decompose_raw_system_numerics", () => {
            var index = input_index++ & 7;
            if (Matrix4x4.Decompose(sma[index], out var s, out var r, out var t)) {
                sink += s.X + s.Y + s.Z + r.X + t.X;
            }
        }, null);
        row("decompose_full_deren", () => {
            var index = input_index++ & 7;
            if (Matrix4x4.Decompose(sma[index], out var s, out var r, out var t)) {
                sink += s.X + s.Y + s.Z + r.X + t.X;
            }
        }, () => {
            var index = input_index++ & 7;
            if (ma[index].try_decompose(out var p, out var r, out var s)) {
                sink += s.x + s.y + s.z + r.x + p.x;
            }
        });
        row("equality", () => {
            var index = input_index++ & 7;
            sink += sma[index] == smb[index] ? 1 : 0;
        }, () => {
            var index = input_index++ & 7;
            sink += ma[index] == mb[index] ? 1 : 0;
        });
        row("matrix_copy", () => {
            var index = input_index++ & 7;
            var value = sma[index];
            sink += value.M11 + value.M22 + value.M33 + value.M44;
        }, () => {
            var index = input_index++ & 7;
            var value = ma[index];
            sink += value.m00 + value.m11 + value.m22 + value.m33;
        });
        row("convert_deren_to_numerics", null, () => {
            var index = input_index++ & 7;
            var value = to_sn(ma[index]);
            sink += value.M11 + value.M22 + value.M33 + value.M41;
        });
        row("convert_numerics_to_deren", null, () => {
            var index = input_index++ & 7;
            var value = from_sn(sma[index]);
            sink += value.m00 + value.m11 + value.m22 + value.m30;
        });

        lines.Add("notes: inverse Deren row includes finite + bidirectional residual validation; decompose_full_deren includes raw Decompose + rebuild + axis-wise validation; conversions are standalone field-copy costs.");
        lines.Add("sink=" + sink.ToString("F0", CultureInfo.InvariantCulture));
        var text = string.Join(Environment.NewLine, lines) + Environment.NewLine;
        if (path != null) { File.WriteAllText(path, text); }
        Console.Write(text);
    }
}
