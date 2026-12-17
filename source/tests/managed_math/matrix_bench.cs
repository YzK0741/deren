using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Numerics;
using System.Text;
using deren;

internal static class matrix_bench {
    private static double sink;

    private static Matrix4x4 to_sn(matrix_4x4 value) => new(
        value.m00, value.m01, value.m02, value.m03,
        value.m10, value.m11, value.m12, value.m13,
        value.m20, value.m21, value.m22, value.m23,
        value.m30, value.m31, value.m32, value.m33);

    private static (double best, double median) measure(Action action, int iterations) {
        for (var warmup = 0; warmup < 64; ++warmup) { action(); }
        var trials = new double[5];
        for (var trial = 0; trial < 5; ++trial) {
            var start = Stopwatch.GetTimestamp();
            for (var i = 0; i < iterations; ++i) { action(); }
            trials[trial] = (Stopwatch.GetTimestamp() - start) * 1_000_000_000.0 / Stopwatch.Frequency / iterations;
        }
        Array.Sort(trials);
        return (trials[0], trials[2]);
    }

    private static double allocated_per_call(Action action, int iterations) {
        for (var warmup = 0; warmup < 64; ++warmup) { action(); }
        var before = GC.GetAllocatedBytesForCurrentThread();
        for (var i = 0; i < iterations; ++i) { action(); }
        var after = GC.GetAllocatedBytesForCurrentThread();
        return (after - before) / (double)iterations;
    }

    public static void run(string? path) {
        var position = new vector_3(12.5f, -7.25f, 3.75f);
        var angles = new vector_3(23f, -41f, 17f);
        var scale = new vector_3(1.7f, -2.3f, 0.65f);
        var rotation = quaternion.euler(angles);
        var ma = matrix_4x4.trs(position, rotation, scale);
        var mb = matrix_4x4.trs(new vector_3(-4f, 8f, 2f), quaternion.angle_axis(37f, vector_3.up),
                                new vector_3(0.8f, 1.4f, 2.2f));
        var sma = to_sn(ma);
        var smb = to_sn(mb);
        var point = new vector_3(3.5f, -2.25f, 6.75f);
        var spoint = new Vector3(point.x, point.y, point.z);
        var sNativeRotation = new Quaternion(rotation.x, rotation.y, rotation.z, rotation.w);
        var lines = new List<string> {
            "matrix_4x4 benchmark (Release; ns/op; best/median of 5 trials after 64 warmups)",
            "size_bytes=" + System.Runtime.InteropServices.Marshal.SizeOf<matrix_4x4>(),
            "case,sn_best,sn_median,deren_best,deren_median,delta_best_pct,delta_median_pct,sn_alloc_bytes,deren_alloc_bytes",
        };
        void row(string name, Action sn, Action deren, int iterations, bool derenAvailable = true) {
            var (snBest, snMedian) = measure(sn, iterations);
            var snAlloc = allocated_per_call(sn, Math.Min(iterations, 20000));
            if (!derenAvailable) {
                lines.Add(string.Create(CultureInfo.InvariantCulture,
                    $"{name},{snBest:F2},{snMedian:F2},,,,{snAlloc:F3},"));
                return;
            }
            var (dBest, dMedian) = measure(deren, iterations);
            var dAlloc = allocated_per_call(deren, Math.Min(iterations, 20000));
            var deltaBest = (dBest - snBest) / snBest * 100.0;
            var deltaMedian = (dMedian - snMedian) / snMedian * 100.0;
            lines.Add(string.Create(CultureInfo.InvariantCulture,
                $"{name},{snBest:F2},{snMedian:F2},{dBest:F2},{dMedian:F2},{deltaBest:F1},{deltaMedian:F1},{snAlloc:F3},{dAlloc:F3}"));
        }

        row("matrix_multiplication", () => {
            var value = sma * smb;
            sink += value.M11 + value.M22 + value.M33 + value.M44 + value.M41 + value.M42 + value.M43;
        }, () => {
            var value = ma * mb;
            sink += value.m00 + value.m11 + value.m22 + value.m33 + value.m30 + value.m31 + value.m32;
        }, 20000);
        row("trs_construction", () => {
            var value = Matrix4x4.CreateScale(scale.x, scale.y, scale.z) *
                        Matrix4x4.CreateFromQuaternion(sNativeRotation) * Matrix4x4.CreateTranslation(spoint);
            sink += value.M11 + value.M22 + value.M33 + value.M41 + value.M42 + value.M43;
        }, () => {
            var value = matrix_4x4.trs(position, rotation, scale);
            sink += value.m00 + value.m11 + value.m22 + value.m30 + value.m31 + value.m32;
        }, 20000);
        row("transform_point", () => {
            var value = Vector3.Transform(spoint, sma);
            sink += value.X + value.Y + value.Z;
        }, () => {
            var value = ma.transform_point(point);
            sink += value.x + value.y + value.z;
        }, 20000);
        row("transform_vector", () => {
            var value = Vector3.TransformNormal(spoint, sma);
            sink += value.X + value.Y + value.Z;
        }, () => {
            var value = ma.transform_vector(point);
            sink += value.x + value.y + value.z;
        }, 20000);
        row("transpose", () => {
            var value = Matrix4x4.Transpose(sma);
            sink += value.M11 + value.M12 + value.M21 + value.M44;
        }, () => {
            var value = ma.transposed;
            sink += value.m00 + value.m01 + value.m10 + value.m33;
        }, 20000);
        row("determinant", () => {
            sink += sma.GetDeterminant();
        }, () => {
            sink += ma.determinant;
        }, 20000);
        row("inverse", () => {
            if (Matrix4x4.Invert(sma, out var value)) { sink += value.M11 + value.M44 + value.M41; }
        }, () => {
            if (ma.try_inverse(out var value)) { sink += value.m00 + value.m33 + value.m30; }
        }, 10000);
        row("decompose_raw_system_numerics", () => {
            if (Matrix4x4.Decompose(sma, out var s, out var r, out var t)) {
                sink += s.X + s.Y + s.Z + r.X + t.X;
            }
        }, static () => { }, 10000, derenAvailable: false);
        row("decompose_full_deren", () => {
            if (Matrix4x4.Decompose(sma, out var s, out var r, out var t)) {
                sink += s.X + s.Y + s.Z + r.X + t.X;
            }
        }, () => {
            if (ma.try_decompose(out var p, out var r, out var s)) {
                sink += s.x + s.y + s.z + r.x + p.x;
            }
        }, 10000);
        row("equality", () => {
            sink += sma == smb ? 1 : 0;
        }, () => {
            sink += ma == mb ? 1 : 0;
        }, 100000);
        row("matrix_copy", () => {
            var value = sma;
            sink += value.M11 + value.M22 + value.M33 + value.M44;
        }, () => {
            var value = ma;
            sink += value.m00 + value.m11 + value.m22 + value.m33;
        }, 100000);
        lines.Add("sink=" + sink.ToString("F0", CultureInfo.InvariantCulture));
        var text = string.Join(Environment.NewLine, lines) + Environment.NewLine;
        if (path != null) { File.WriteAllText(path, text); }
        Console.Write(text);
    }
}
