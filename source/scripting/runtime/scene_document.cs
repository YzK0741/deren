using System;
using System.Collections.Generic;

namespace deren.runtime;

/// <summary>Loaded scene nodes and their source path.</summary>
internal sealed class scene_document
{
    private readonly List<document_node> root_nodes = [];

    /// <summary>
    /// The path this document was loaded from, or null for a new document.
    /// </summary>
    internal string? path;

    /// <summary>
    /// The document name written to the file; "untitled" for a new document.
    /// </summary>
    internal string name = "untitled";

    /// <summary>
    /// The HDR path of every custom environment lane, indexed by lane minus one: entry 0 is lane 1.
    /// </summary>
    /// <remarks>
    /// Lane 0 is the project-wide map in the project's <c>[lighting] environment_hdr</c>, so it is not
    /// stored here. A null entry keeps whatever the project configured for that lane; an empty string
    /// asks for the procedural sky. The paths are stored as authored, relative to the project root.
    /// </remarks>
    internal readonly string?[] environment_slots = new string?[render_settings.environment.slot_count - 1];

    /// <summary>
    /// The root nodes in file order.
    /// </summary>
    internal IReadOnlyList<document_node> roots => this.root_nodes;

    /// <summary>
    /// Finds the node with <paramref name="uid"/>, depth first, or null when the document has none.
    /// </summary>
    internal document_node? find(Guid uid)
    {
        return find_in(this.root_nodes, uid);
    }

    internal void add_root(document_node node)
    {
        this.root_nodes.Add(node);
    }

    private static document_node? find_in(IReadOnlyList<document_node> nodes, Guid uid)
    {
        foreach (var node in nodes) {
            if (node.uid == uid) {
                return node;
            }
            var found = find_in(node.children, uid);
            if (found != null) {
                return found;
            }
        }
        return null;
    }
}
