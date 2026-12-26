using System;
using System.Collections.Generic;

namespace Wangzai.Office
{
    internal sealed class FollowUp
    {
        public Guid FollowUpId;
        public int ItemVersion;
        public DateTime FromUtc, UntilUtc;
    }

    // Only identifiers and timing cross this boundary. Memory text stays inside
    // the verified office page and is never handed to the desktop pet.
    internal interface IFollowUpSource
    {
        IList<FollowUp> ListDue(DateTime nowUtc);
        bool IsEligible(Guid followUpId, int itemVersion, DateTime nowUtc);
        bool OpenDetail(Guid followUpId, int itemVersion);
        void Finish(Guid followUpId, string outcome);
        event Action<IReadOnlyList<Guid>> Invalidated;
    }

    internal sealed class EmptyFollowUpSource : IFollowUpSource
    {
        public IList<FollowUp> ListDue(DateTime nowUtc) { return new FollowUp[0]; }
        public bool IsEligible(Guid followUpId, int itemVersion, DateTime nowUtc) { return false; }
        public bool OpenDetail(Guid followUpId, int itemVersion) { return false; }
        public void Finish(Guid followUpId, string outcome) { }
        public event Action<IReadOnlyList<Guid>> Invalidated { add { } remove { } }
    }
}
