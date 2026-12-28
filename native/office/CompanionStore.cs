using System;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using Newtonsoft.Json;

namespace Wangzai.Office
{
    // Settings, budget counters and delivery records for proactive companion moments.
    // Holds no memory text, prompts or input content.
    internal sealed class CompanionStore
    {
        public const string FileName = "companion.v1.dat";
        private readonly object gate = new object();
        private readonly string file;
        private readonly Func<byte[], byte[]> protect, unprotect;
        private CompanionState state = new CompanionState();
        public bool Unreadable { get; private set; }
        public bool Present { get { lock (gate) return File.Exists(file); } }

        public CompanionStore(string file = null, Func<byte[], byte[]> protect = null, Func<byte[], byte[]> unprotect = null)
        {
            this.file = file ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Wangzai", "Office", "Companion", FileName);
            this.protect = protect ?? (bytes => ProtectedData.Protect(bytes, null, DataProtectionScope.CurrentUser));
            this.unprotect = unprotect ?? (bytes => ProtectedData.Unprotect(bytes, null, DataProtectionScope.CurrentUser));
            try
            {
                string folder = Path.GetDirectoryName(this.file);
                if (Directory.Exists(folder))
                    foreach (string leftover in Directory.GetFiles(folder, Path.GetFileName(this.file) + ".*.tmp"))
                        File.Delete(leftover);
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            Load();
        }

        public bool Load()
        {
            lock (gate)
            {
                Unreadable = false;
                state = new CompanionState();
                if (!File.Exists(file)) return true;
                try
                {
                    var parsed = JsonConvert.DeserializeObject<CompanionState>(Encoding.UTF8.GetString(unprotect(File.ReadAllBytes(file))), Json.Settings);
                    if (parsed == null || parsed.SchemaVersion != 1 || parsed.Settings == null || parsed.Deliveries == null || parsed.Recent == null ||
                        parsed.UsedKeys == null || parsed.Stats == null) throw new InvalidDataException();
                    // A crash between "reserved" and "shown" leaves an undecidable placeholder. Count it as shown and never repeat it.
                    state = parsed;
                    if (parsed.Deliveries.Any(d => d.State == "reserved"))
                    {
                        var policy = new CompanionEngine();
                        Transact(work => {
                            foreach (var d in work.Deliveries.Where(x => x.State == "reserved").OrderBy(x => x.AtUtc).ToList())
                                policy.Shown(work, d.Id, d.AtUtc, d.AtUtc.ToLocalTime());
                            return true;
                        });
                    }
                    return true;
                }
                catch (Exception) { Unreadable = true; return false; }
            }
        }

        public void Reset()
        {
            lock (gate)
            {
                if (File.Exists(file)) File.Delete(file);
                state = new CompanionState();
                Unreadable = false;
            }
        }

        public CompanionState Current { get { lock (gate) return state; } }

        public T Transact<T>(Func<CompanionState, T> change)
        {
            lock (gate)
            {
                if (Unreadable) throw new MemoryException("unavailable", "陪伴记录暂时无法读取，主动陪伴已暂停。");
                var work = Json.Clone(state);
                work.Revision = state.Revision + 1;
                T result = change(work);
                byte[] json = Encoding.UTF8.GetBytes(JsonConvert.SerializeObject(work, Json.Settings));
                string temp = file + "." + Guid.NewGuid().ToString("N") + ".tmp";
                try
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(file));
                    File.WriteAllBytes(temp, protect(json));
                    if (File.Exists(file)) File.Replace(temp, file, null);
                    else File.Move(temp, file);
                }
                catch (Exception)
                {
                    throw new MemoryException("unavailable", "陪伴设置未能写入本机，请检查目录权限后重试。");
                }
                finally { if (File.Exists(temp)) File.Delete(temp); }
                state = work;
                return result;
            }
        }
    }
}
