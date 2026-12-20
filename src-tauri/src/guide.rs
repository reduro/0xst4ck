use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ErrorSolution {
    pub id: String,
    pub tag: String,
    pub severity: String, // "critical", "warning", "info", "success"
    pub title: String,
    pub description: String,
    pub symptoms: Vec<String>,
    pub solutions: Vec<String>,
    pub action_tab: Option<String>,
    pub action_label: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ErrorCategory {
    pub id: String,
    pub name: String,
    pub icon: String,
    pub items: Vec<ErrorSolution>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LauncherErrorGuide {
    pub categories: Vec<ErrorCategory>,
}

pub fn get_error_guide_data(lang: &str) -> LauncherErrorGuide {
    let is_fr = lang.to_lowercase().starts_with("fr");

    if is_fr {
        LauncherErrorGuide {
            categories: vec![
                ErrorCategory {
                    id: "crash".to_string(),
                    name: "Crashs & Lancement".to_string(),
                    icon: "AlertTriangle".to_string(),
                    items: vec![
                        ErrorSolution {
                            id: "game_instant_close".to_string(),
                            tag: "CRASH IMMÉDIAT".to_string(),
                            severity: "critical".to_string(),
                            title: "Le jeu se ferme tout de suite après avoir cliqué sur « Jouer »".to_string(),
                            description: "Le jeu semble démarrer puis se coupe instantanément sans message d'erreur.".to_string(),
                            symptoms: vec![
                                "L'exécutable apparaît dans le gestionnaire des tâches puis disparaît".to_string(),
                                "Aucune fenêtre de jeu ne s'ouvre".to_string(),
                            ],
                            solutions: vec![
                                "Vérifiez que votre client Steam officiel est bien lancé et connecté en arrière-plan.".to_string(),
                                "Vérifiez si votre antivirus Windows Defender n'a pas mis un fichier du jeu en quarantaine (faux positif fréquent).".to_string(),
                                "Sur la fiche du jeu, essayez de changer le mode de lancement (ex: passez en mode Spacewar ou Direct).".to_string(),
                                "Si le jeu nécessite des redistribuables DirectX / Visual C++, vérifiez qu'ils sont bien installés sur votre PC.".to_string(),
                            ],
                            action_tab: Some("library".to_string()),
                            action_label: Some("Ouvrir la Bibliothèque".to_string()),
                        },
                        ErrorSolution {
                            id: "exe_not_found".to_string(),
                            tag: "FICHIER MANQUANT".to_string(),
                            severity: "warning".to_string(),
                            title: "Erreur « L'exécutable n'existe pas »".to_string(),
                            description: "Le launcher ne trouve pas le fichier .exe au chemin configuré.".to_string(),
                            symptoms: vec![
                                "Le bouton Jouer affiche une notification d'erreur de chemin".to_string(),
                                "Le jeu a été déplacé ou renommé sur un autre disque".to_string(),
                            ],
                            solutions: vec![
                                "Ouvrez la fiche du jeu dans la bibliothèque.".to_string(),
                                "Dans la section « Emplacement de l'exécutable », cliquez sur « Modifier ».".to_string(),
                                "Renseignez le nouveau chemin exact de votre fichier .exe et enregistrez.".to_string(),
                            ],
                            action_tab: Some("library".to_string()),
                            action_label: Some("Vérifier les jeux".to_string()),
                        },
                    ],
                },
                ErrorCategory {
                    id: "multiplayer".to_string(),
                    name: "Multijoueur & Réseau".to_string(),
                    icon: "Wifi".to_string(),
                    items: vec![
                        ErrorSolution {
                            id: "overlay_not_working".to_string(),
                            tag: "OVERLAY STEAM".to_string(),
                            severity: "warning".to_string(),
                            title: "L'overlay Steam (Shift + Tab) ne s'affiche pas en jeu".to_string(),
                            description: "Impossible d'ouvrir l'overlay pour inviter des amis en jeu.".to_string(),
                            symptoms: vec![
                                "La combinaison Shift + Tab ne fait rien une fois le jeu lancé".to_string(),
                                "Les invitations d'amis n'arrivent pas".to_string(),
                            ],
                            solutions: vec![
                                "Vérifiez que l'application Steam officielle est bien ouverte AVANT de lancer le jeu.".to_string(),
                                "Dans Steam, allez dans Paramètres > Dans un jeu > activez l'option « Activer l'overlay Steam en jeu ».".to_string(),
                                "Désactivez les overlays tiers en conflit (Discord, RivaTuner, GeForce Experience, MSI Afterburner).".to_string(),
                            ],
                            action_tab: None,
                            action_label: None,
                        },
                        ErrorSolution {
                            id: "cant_join_friends".to_string(),
                            tag: "CONNEXION SALON".to_string(),
                            severity: "critical".to_string(),
                            title: "Impossible de rejoindre la partie de vos amis (Erreur de salon / Room)".to_string(),
                            description: "Vous ne trouvez pas la partie de vos amis ou la connexion échoue.".to_string(),
                            symptoms: vec![
                                "Message « Partie introuvable » ou « Version mismatch »".to_string(),
                                "Échec lors de la tentative de rejoindre un lobby".to_string(),
                            ],
                            solutions: vec![
                                "Assurez-vous que vous et vos amis avez exactement la MÊME version du jeu.".to_string(),
                                "Vérifiez que votre pare-feu Windows autorise le jeu à communiquer sur les réseaux privés et publics.".to_string(),
                                "Assurez-vous que vos amis et vous lancez le jeu avec le même mode de lancement.".to_string(),
                            ],
                            action_tab: None,
                            action_label: None,
                        },
                    ],
                },
                ErrorCategory {
                    id: "generator".to_string(),
                    name: "Générateur Steam & Manifestes".to_string(),
                    icon: "FileCode".to_string(),
                    items: vec![
                        ErrorSolution {
                            id: "cloudflare_blocked".to_string(),
                            tag: "VÉRIFICATION WEB".to_string(),
                            severity: "warning".to_string(),
                            title: "Erreur « Protection Cloudflare active » dans le Générateur Steam".to_string(),
                            description: "La génération automatique par nom ou AppID ne parvient pas à récupérer le script en ligne.".to_string(),
                            symptoms: vec![
                                "Le bouton Générer affiche un message d'échec ou de blocage web".to_string(),
                            ],
                            solutions: vec![
                                "Téléchargez manuellement votre script .lua depuis votre navigateur habituel.".to_string(),
                                "Dans l'onglet « Générer Steam », glissez-déposez directement votre fichier .lua dans le cadre en pointillés.".to_string(),
                                "Le launcher traitera et installera le fichier automatiquement dans votre Steam sans passer par le web.".to_string(),
                            ],
                            action_tab: Some("generate".to_string()),
                            action_label: Some("Aller au Générateur Steam".to_string()),
                        },
                        ErrorSolution {
                            id: "manifest_server_down".to_string(),
                            tag: "SERVEUR INACCESSIBLE".to_string(),
                            severity: "info".to_string(),
                            title: "Téléchargement bloqué ou manifeste introuvable sur Steam".to_string(),
                            description: "OpenSteamTool ne parvient pas à télécharger les fichiers du jeu.".to_string(),
                            symptoms: vec![
                                "Le téléchargement Steam reste à 0 Mo/s ou affiche « Erreur de manifeste »".to_string(),
                            ],
                            solutions: vec![
                                "Rendez-vous dans les « Paramètres » du launcher.".to_string(),
                                "Dans la section « Serveur OpenSteamTool », essayez de changer de serveur (par exemple passez de 20770407 à SDM ou WuDRM).".to_string(),
                                "Redémarrez complètement votre client Steam pour appliquer la nouvelle source.".to_string(),
                            ],
                            action_tab: Some("settings".to_string()),
                            action_label: Some("Changer de serveur dans les Paramètres".to_string()),
                        },
                    ],
                },
                ErrorCategory {
                    id: "general".to_string(),
                    name: "Installation & Steam".to_string(),
                    icon: "HelpCircle".to_string(),
                    items: vec![
                        ErrorSolution {
                            id: "steam_not_detected".to_string(),
                            tag: "RÉPERTOIRE STEAM".to_string(),
                            severity: "info".to_string(),
                            title: "Steam n'est pas détecté automatiquement par le launcher".to_string(),
                            description: "Le launcher ne trouve pas l'emplacement par défaut de votre installation Steam.".to_string(),
                            symptoms: vec![
                                "L'importation Steam ne trouve aucun jeu ou affiche un chemin vide".to_string(),
                            ],
                            solutions: vec![
                                "Allez dans « Paramètres ».".to_string(),
                                "Dans le champ « Répertoire d'installation Steam », entrez le chemin exact de votre dossier Steam (ex: C:\\Program Files (x86)\\Steam).".to_string(),
                                "Enregistrez les paramètres, puis relancez « Importer Steam » depuis l'accueil.".to_string(),
                            ],
                            action_tab: Some("settings".to_string()),
                            action_label: Some("Configurer le chemin Steam".to_string()),
                        },
                        ErrorSolution {
                            id: "antivirus_warning".to_string(),
                            tag: "ANTIVIRUS".to_string(),
                            severity: "warning".to_string(),
                            title: "Faux positifs antivirus sur les fichiers du jeu".to_string(),
                            description: "Votre logiciel de sécurité supprime ou bloque un composant au lancement.".to_string(),
                            symptoms: vec![
                                "Une notification Windows Defender s'affiche au lancement".to_string(),
                                "Un fichier .dll disparaît du dossier du jeu".to_string(),
                            ],
                            solutions: vec![
                                "Ouvrez la Sécurité Windows > Protection contre les virus et menaces.".to_string(),
                                "Allez dans Historique de protection et restaurez le fichier bloqué s'il provient de votre jeu.".to_string(),
                                "Ajoutez le dossier de vos jeux aux « Exclusions » de votre antivirus pour éviter les blocages intempestifs.".to_string(),
                            ],
                            action_tab: None,
                            action_label: None,
                        },
                    ],
                },
            ],
        }
    } else {
        LauncherErrorGuide {
            categories: vec![
                ErrorCategory {
                    id: "crash".to_string(),
                    name: "Crashes & Startup".to_string(),
                    icon: "AlertTriangle".to_string(),
                    items: vec![
                        ErrorSolution {
                            id: "game_instant_close".to_string(),
                            tag: "INSTANT CRASH".to_string(),
                            severity: "critical".to_string(),
                            title: "Game closes immediately after clicking 'Play'".to_string(),
                            description: "The game appears to start then exits instantly without error dialogs.".to_string(),
                            symptoms: vec![
                                "Executable shows briefly in Task Manager then disappears".to_string(),
                                "No game window appears".to_string(),
                            ],
                            solutions: vec![
                                "Ensure your official Steam client is running and signed in in the background.".to_string(),
                                "Check Windows Defender / Antivirus history for quarantined game files (common false positives).".to_string(),
                                "On the game page, try switching launch mode (e.g. Spacewar or Direct).".to_string(),
                                "Ensure all required Visual C++ and DirectX runtimes are installed on your computer.".to_string(),
                            ],
                            action_tab: Some("library".to_string()),
                            action_label: Some("Open Library".to_string()),
                        },
                        ErrorSolution {
                            id: "exe_not_found".to_string(),
                            tag: "MISSING FILE".to_string(),
                            severity: "warning".to_string(),
                            title: "Error 'Executable does not exist'".to_string(),
                            description: "The launcher cannot find the .exe file at the specified path.".to_string(),
                            symptoms: vec![
                                "Play button triggers a path not found warning".to_string(),
                                "Game was moved to another drive or folder".to_string(),
                            ],
                            solutions: vec![
                                "Open the game's details page in the Library.".to_string(),
                                "In the executable path section, click 'Edit'.".to_string(),
                                "Provide the exact new path to your .exe file and save.".to_string(),
                            ],
                            action_tab: Some("library".to_string()),
                            action_label: Some("Check Games".to_string()),
                        },
                    ],
                },
                ErrorCategory {
                    id: "multiplayer".to_string(),
                    name: "Multiplayer & Network".to_string(),
                    icon: "Wifi".to_string(),
                    items: vec![
                        ErrorSolution {
                            id: "overlay_not_working".to_string(),
                            tag: "STEAM OVERLAY".to_string(),
                            severity: "warning".to_string(),
                            title: "Steam Overlay (Shift + Tab) does not show in-game".to_string(),
                            description: "Unable to bring up the Steam overlay to invite friends.".to_string(),
                            symptoms: vec![
                                "Pressing Shift + Tab does nothing once in game".to_string(),
                                "Friend game invites do not show up".to_string(),
                            ],
                            solutions: vec![
                                "Make sure Steam is open BEFORE launching the game.".to_string(),
                                "In Steam Settings > In Game, ensure 'Enable the Steam Overlay while in-game' is checked.".to_string(),
                                "Disable third-party overlays (Discord, RivaTuner, GeForce Experience, MSI Afterburner).".to_string(),
                            ],
                            action_tab: None,
                            action_label: None,
                        },
                        ErrorSolution {
                            id: "cant_join_friends".to_string(),
                            tag: "LOBBY JOIN ERROR".to_string(),
                            severity: "critical".to_string(),
                            title: "Unable to join friend's multiplayer lobby".to_string(),
                            description: "Cannot see friend's lobby or connection fails upon joining.".to_string(),
                            symptoms: vec![
                                "Error 'Game not found' or 'Version mismatch'".to_string(),
                                "Connection timeout when joining lobby".to_string(),
                            ],
                            solutions: vec![
                                "Make sure you and your friends run the EXACT same game version.".to_string(),
                                "Ensure Windows Firewall allows the game to communicate on private and public networks.".to_string(),
                                "Make sure you and your friends use the same launch mode.".to_string(),
                            ],
                            action_tab: None,
                            action_label: None,
                        },
                    ],
                },
                ErrorCategory {
                    id: "generator".to_string(),
                    name: "Steam Generator & Manifests".to_string(),
                    icon: "FileCode".to_string(),
                    items: vec![
                        ErrorSolution {
                            id: "cloudflare_blocked".to_string(),
                            tag: "WEB CHALLENGE".to_string(),
                            severity: "warning".to_string(),
                            title: "'Cloudflare protection active' message in Steam Generator".to_string(),
                            description: "Automatic generation cannot download the online script.".to_string(),
                            symptoms: vec![
                                "Generate button shows web challenge or failure message".to_string(),
                            ],
                            solutions: vec![
                                "Download your .lua script directly from your regular web browser.".to_string(),
                                "In the Steam Generator tab, drag & drop the .lua file directly into the dashed area.".to_string(),
                                "The launcher installs the script locally into Steam without needing the web API.".to_string(),
                            ],
                            action_tab: Some("generate".to_string()),
                            action_label: Some("Go to Steam Generator".to_string()),
                        },
                        ErrorSolution {
                            id: "manifest_server_down".to_string(),
                            tag: "MANIFEST ERROR".to_string(),
                            severity: "info".to_string(),
                            title: "Download stuck or manifest error in Steam".to_string(),
                            description: "OpenSteamTool cannot fetch game files from the configured manifest server.".to_string(),
                            symptoms: vec![
                                "Steam download sits at 0 MB/s or reports manifest error".to_string(),
                            ],
                            solutions: vec![
                                "Open 'Settings' in the launcher.".to_string(),
                                "In the 'OpenSteamTool Server' section, pick an alternate server (e.g. switch to SDM or WuDRM).".to_string(),
                                "Restart your Steam client completely to apply the new manifest source.".to_string(),
                            ],
                            action_tab: Some("settings".to_string()),
                            action_label: Some("Switch server in Settings".to_string()),
                        },
                    ],
                },
                ErrorCategory {
                    id: "general".to_string(),
                    name: "Installation & Steam".to_string(),
                    icon: "HelpCircle".to_string(),
                    items: vec![
                        ErrorSolution {
                            id: "steam_not_detected".to_string(),
                            tag: "STEAM DIRECTORY".to_string(),
                            severity: "info".to_string(),
                            title: "Steam installation is not automatically detected".to_string(),
                            description: "Launcher cannot locate your Steam default installation directory.".to_string(),
                            symptoms: vec![
                                "Steam import shows empty path or finds no games".to_string(),
                            ],
                            solutions: vec![
                                "Open 'Settings'.".to_string(),
                                "In 'Steam Installation Folder', type the exact path to your Steam folder (e.g. C:\\Program Files (x86)\\Steam).".to_string(),
                                "Save settings, then click 'Import Steam' from the Home screen.".to_string(),
                            ],
                            action_tab: Some("settings".to_string()),
                            action_label: Some("Configure Steam Path".to_string()),
                        },
                        ErrorSolution {
                            id: "antivirus_warning".to_string(),
                            tag: "ANTIVIRUS".to_string(),
                            severity: "warning".to_string(),
                            title: "Antivirus false positives on game files".to_string(),
                            description: "Security software blocks or quarantines files at startup.".to_string(),
                            symptoms: vec![
                                "Windows Defender notification pops up on launch".to_string(),
                                "A .dll file disappears from the game folder".to_string(),
                            ],
                            solutions: vec![
                                "Open Windows Security > Virus & threat protection.".to_string(),
                                "Go to Protection history and restore the flagged file if it comes from your game.".to_string(),
                                "Add your games folder to your antivirus 'Exclusions' list to prevent recurring false flags.".to_string(),
                            ],
                            action_tab: None,
                            action_label: None,
                        },
                    ],
                },
            ],
        }
    }
}
