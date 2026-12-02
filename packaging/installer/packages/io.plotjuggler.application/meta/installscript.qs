// SPDX-License-Identifier: MPL-2.0
//
// PlotJuggler 4 IFW install script.
//
// Behavior:
// - Creates Start Menu + Desktop shortcuts on Windows.
// - Refuses a directory that already holds an installation; the user uninstalls it
//   first. A purge started from this unelevated installer aborts under Program Files
//   yet exits 0 (IFW 4.7); see README.md, "Install-time behaviour".

var targetDirectoryPage = null;

function Component()
{
    component.loaded.connect(this, this.installerLoaded);
}

Component.prototype.isDefault = function()
{
    return true;
}

Component.prototype.createOperations = function()
{
    try {
        component.createOperations();
        if (systemInfo.productType === "windows") {
            component.addOperation("CreateShortcut",
                "@TargetDir@/bin/PlotJuggler4.exe",
                "@StartMenuDir@/PlotJuggler 4.lnk",
                "workingDirectory=@TargetDir@/bin", "iconId=0",
                "description=Launch PlotJuggler 4");
            component.addOperation("CreateShortcut",
                "@TargetDir@/bin/PlotJuggler4.exe",
                "@DesktopDir@/PlotJuggler 4.lnk",
                "workingDirectory=@TargetDir@/bin", "iconId=0",
                "description=Launch PlotJuggler 4");
        }
    } catch (e) {
        console.log(e);
    }
}

// Custom target-directory page — https://stackoverflow.com/a/46614107
Component.prototype.installerLoaded = function()
{
    // The maintenance tool runs this script too, and during an update its TargetDir is
    // the existing installation, which targetDirectoryChanged would refuse. A
    // command-line run has no gui.
    if (!installer.isInstaller() || installer.isCommandLineInstance())
        return;

    installer.setDefaultPageVisible(QInstaller.TargetDirectory, false);
    installer.addWizardPage(component, "TargetWidget", QInstaller.TargetDirectory);

    targetDirectoryPage = gui.pageWidgetByObjectName("DynamicTargetWidget");
    targetDirectoryPage.windowTitle = "Choose Installation Directory";
    targetDirectoryPage.description.setText("Please select where PlotJuggler 4 will be installed:");
    targetDirectoryPage.targetDirectory.textChanged.connect(this, this.targetDirectoryChanged);
    targetDirectoryPage.targetDirectory.setText(installer.value("TargetDir"));
    targetDirectoryPage.targetChooser.released.connect(this, this.targetChooserClicked);
}

Component.prototype.targetChooserClicked = function()
{
    var dir = QFileDialog.getExistingDirectory("", targetDirectoryPage.targetDirectory.text);
    targetDirectoryPage.targetDirectory.setText(dir);
}

Component.prototype.targetDirectoryChanged = function()
{
    var dir = targetDirectoryPage.targetDirectory.text;
    var exists = installer.fileExists(dir);
    var installed = exists && installer.fileExists(dir + "/maintenancetool.exe");
    // "complete" drives this dynamic page's Next button; gui.rejectPage() from the next
    // page's entered signal does not go back (IFW 4.7).
    targetDirectoryPage.complete = !installed;
    if (installed) {
        targetDirectoryPage.warning.setText("<p style=\"color: red\">PlotJuggler 4 is already installed here. " +
            "Uninstall it first (Settings &gt; Apps &gt; Installed apps, or maintenancetool.exe in this directory, " +
            "\"Remove all components\"), then run this setup again; or choose another directory.</p>");
    }
    else if (exists) {
        targetDirectoryPage.warning.setText("<p style=\"color: red\">Installing into an existing directory. Its contents will be wiped on uninstall.</p>");
    }
    else {
        targetDirectoryPage.warning.setText("");
    }
    installer.setValue("TargetDir", dir);
}
