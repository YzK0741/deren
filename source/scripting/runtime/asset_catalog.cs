using deren.scripting;

namespace deren.runtime {
    internal readonly unsafe struct asset_catalog {
        private readonly delegate* unmanaged<utf8_view, utf8_view*, script_status> directory;

        private asset_catalog(delegate* unmanaged<utf8_view, utf8_view*, script_status> query) {
            directory = query;
        }

        internal static asset_catalog? open() {
            var core = managed_bootstrap.core;
            if (core.get_module == null) { return null; }
            void* address;
            uint size;
            var status = core.get_module((uint)native_module.asset_catalog, &address, &size);
            if (status != script_status.success || address == null || size < sizeof(nint)) { return null; }
            return new asset_catalog(*(delegate* unmanaged<utf8_view, utf8_view*, script_status>*)address);
        }

        internal string? asset_directory(string id) {
            if (directory == null) { return null; }
            using var identifier = native_string.create(id);
            utf8_view path;
            return directory(identifier.view, &path) == script_status.success && path.data != null ? path.decode() : null;
        }
    }
}
