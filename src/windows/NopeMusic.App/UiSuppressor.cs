using System;

namespace NopeMusic.App;

/// <summary>
/// Suppresses the shell's change handlers while control values are written
/// programmatically. Scopes nest: handlers stay suppressed until the outermost
/// scope is released, so a nested rebuild cannot re-enable them early.
/// </summary>
internal sealed class UiSuppressor
{
    private int _depth;

    public bool IsSuppressed => _depth > 0;

    public IDisposable Begin()
    {
        ++_depth;
        return new Scope(this);
    }

    private sealed class Scope : IDisposable
    {
        private UiSuppressor? _owner;

        public Scope(UiSuppressor owner) => _owner = owner;

        public void Dispose()
        {
            var owner = _owner;
            if (owner is null)
            {
                return;
            }
            _owner = null;
            if (owner._depth > 0)
            {
                --owner._depth;
            }
        }
    }
}
