using System.IO;
using System.Windows;

namespace PatrolSense;

public partial class App : Application
{
    Mutex? single;

    protected override void OnStartup(StartupEventArgs e)
    {
        base.OnStartup(e);
        // Developer options: PatrolSense.exe --test out.txt | --shots folder | --listen seconds out.txt
        if (e.Args is ["--test", var file]) { Environment.ExitCode = Checks.Run(file); Shutdown(Environment.ExitCode); return; }
        if (e.Args is ["--shots", var dir]) 
        {
            try { PatrolSense.MainWindow.SaveScreens(dir); }
            catch (Exception x) { Directory.CreateDirectory(dir); File.WriteAllText(Path.Combine(dir, "error.txt"), x.ToString()); }
            Shutdown();
            return;
        }
        if (e.Args is ["--listen", var secs, var log]) { Checks.Listen(int.Parse(secs), log); Shutdown(); return; }

        if (e.Args is ["--smoke", var report]) { PatrolSense.MainWindow.Smoke(report); return; }

        single = new Mutex(true, "PatrolSense.Windows", out bool first);
        if (!first) { Shutdown(); return; }
        DispatcherUnhandledException += (_, x) =>
        {
            try { File.AppendAllText(Path.Combine(Settings.Folder, "PatrolSense-error.txt"), $"{DateTime.Now:s} {x.Exception}\r\n"); } catch (IOException) { }
        };
        new MainWindow().Show();
    }
}
