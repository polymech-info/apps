#include "i18n.h"

#define VR_COPY_COMMON_TAIL \
    "Settings", "Waveform", "Spectrum", "Waterfall", "RPM", "Tracking", \
    "Patterns", "Analysis window", "Continuous tone", "Periodic knocking", "Modulation", \
    "Stability", "Duration", "No patterns detected", \
    "Limits", "Full band", "Mechanical", "Whistle", "Impacts", "Advanced detection", \
    "Follow limits on plots", "Original recording is never modified", \
    "Ignore this frequency", "Ignore frequency and harmonics", "Clear exclusions", \
    "Estimated RPM", "Fundamental", "Input", "Audio drops", "Peak hold", \
    "Confidence", "Start monitoring to view the signal graph.", \
    "48 kHz · PCM16 · Mono · Raw input", \
    "Recording", "Open WAV…", "Play", "Playing file", "No WAV files in recordings/", \
    "Playback speed", "Filling analysis buffers…", "Play on speakers", \
    "Output device", "(default)", "Listen", "Off", "Original", "Bandpass", "Notch", "Track", \
    "Envelope", "A/B", "Raw", "Filtered", "Follow analysis limits", "Monitor gain", \
    "Timeline", "Harmonic ÷", "Cursor", "Wave scale", "Smooth", \
    "Loop region", "in", "out"

static const vr_copy k_copy[] = {
    {
        "Voice recorder", "Language", "Source", "Microphone", "System sound",
        "Device", "Refresh", "Monitor", "Record", "Stop",
        "Ready", "Monitoring", "Recording", "Input", "Spectrum",
        "Peak", "Frames", "Dropped", "Callback", "Saved",
        "No device", "Translucent",
        VR_COPY_COMMON_TAIL, 0
    },
    {
        "Sprachaufnahme", "Sprache", "Quelle", "Mikrofon", "Systemton",
        "Gerät", "Aktualisieren", "Überwachen", "Aufnehmen", "Stopp",
        "Bereit", "Überwachung", "Aufnahme", "Eingang", "Spektrum",
        "Spitze", "Rahmen", "Verworfen", "Rückruf", "Gespeichert",
        "Kein Gerät", "Durchscheinend",
        "Einstellungen", "Wellenform", "Spektrum", "Wasserfall", "Drehzahl", "Verfolgung",
        "Muster", "Analysefenster", "Dauerton", "Periodisches Klopfen", "Modulation",
        "Stabilität", "Dauer", "Keine Muster erkannt",
        "Grenzen", "Volles Band", "Mechanik", "Pfeifton", "Impakte", "Erweitert", \
        "Grenzen in Plots", "Originalaufnahme unverändert", \
        "Frequenz ignorieren", "Frequenz und Obertöne ignorieren", "Ausschlüsse löschen", \
        "Geschätzte U/min", "Grundfrequenz", "Eingang", "Audio-Verluste", "Spitzenhalte",
        "Konfidenz", "Überwachung starten, um das Diagramm zu sehen.",
        "48 kHz · PCM16 · Mono · Rohsignal",
        "Aufnahme", "WAV öffnen…", "Abspielen", "Datei wird abgespielt", "Keine WAV-Dateien in recordings/",
        "Wiedergabegeschwindigkeit", "Analyse-Puffer füllen…", "Über Lautsprecher", \
        "Ausgabegerät", "(Standard)", "Abhören", "Aus", "Original", "Bandpass", "Kerbe", \
        "Verfolgen", "Hüllkurve", "A/B", "Roh", "Gefiltert", "Analyse-Grenzen folgen", \
        "Monitor-Verstärkung", \
        "Zeitleiste", "Harmonische ÷", "Cursor", "Wellenform-Skalierung", "Glätten", \
        "Schleife", "Ein", "Aus", 0
    },
    {
        "Enregistreur", "Langue", "Source", "Microphone", "Son système",
        "Appareil", "Actualiser", "Surveiller", "Enregistrer", "Arrêter",
        "Prêt", "Surveillance", "Enregistrement", "Entrée", "Spectre",
        "Crête", "Trames", "Perdues", "Rappel", "Enregistré",
        "Aucun appareil", "Translucide",
        "Réglages", "Forme d'onde", "Spectre", "Cascade", "RPM", "Suivi",
        "Motifs", "Fenêtre d'analyse", "Tonalité continue", "Coups périodiques", "Modulation",
        "Stabilité", "Durée", "Aucun motif détecté",
        "Limites", "Bande complète", "Mécanique", "Sifflement", "Impacts", "Avancé", \
        "Suivre limites sur les graphes", "Enregistrement original inchangé", \
        "Ignorer cette fréquence", "Ignorer fréquence et harmoniques", "Effacer exclusions", \
        "RPM estimé", "Fondamental", "Entrée", "Pertes audio", "Crête maintenue",
        "Confiance", "Démarrez la surveillance pour afficher le graphe.",
        "48 kHz · PCM16 · Mono · entrée brute",
        "Enregistrement", "Ouvrir WAV…", "Lecture", "Fichier en lecture", "Aucun WAV dans recordings/",
        "Vitesse de lecture", "Remplissage des tampons…", "Lire sur les haut-parleurs", \
        "Sortie audio", "(défaut)", "Écoute", "Arrêt", "Original", "Passe-bande", "Encoche", \
        "Suivi", "Enveloppe", "A/B", "Brut", "Filtré", "Suivre limites analyse", "Gain écoute", \
        "Chronologie", "Harmonique ÷", "Curseur", "Échelle onde", "Lissage", \
        "Boucle", "début", "fin", 0
    },
    {
        "Grabadora", "Idioma", "Fuente", "Micrófono", "Sonido del sistema",
        "Dispositivo", "Actualizar", "Monitor", "Grabar", "Detener",
        "Lista", "Monitoreo", "Grabando", "Entrada", "Espectro",
        "Pico", "Tramas", "Perdidas", "Retorno", "Guardado",
        "Ningún dispositivo", "Translúcido",
        VR_COPY_COMMON_TAIL, 0
    },
    {
        "Registratore", "Lingua", "Sorgente", "Microfono", "Audio di sistema",
        "Dispositivo", "Aggiorna", "Monitora", "Registra", "Stop",
        "Pronto", "Monitoraggio", "Registrazione", "Ingresso", "Spettro",
        "Picco", "Frame", "Scartati", "Callback", "Salvato",
        "Nessun dispositivo", "Traslucido",
        VR_COPY_COMMON_TAIL, 0
    },
    {
        "录音", "语言", "来源", "麦克风", "系统声音",
        "设备", "刷新", "监听", "录制", "停止",
        "就绪", "监听中", "录制中", "输入", "频谱",
        "峰值", "帧", "丢弃", "回调", "已保存",
        "没有设备", "半透明",
        "设置", "波形", "频谱", "瀑布图", "转速", "跟踪",
        "模式", "分析窗口", "连续音", "周期敲击", "调制",
        "稳定性", "持续时间", "未检测到模式",
        "限制", "全频带", "机械", "哨音", "冲击", "高级", \
        "图上跟随限制", "原始录音不修改",
        "估计转速", "基频", "输入", "音频丢帧", "峰值保持",
        "置信度", "开始监听以显示信号图。",
        "48 kHz · PCM16 · 单声道 · 原始输入",
        "录音文件", "打开 WAV…", "播放", "正在播放", "recordings/ 中没有 WAV", "播放速度",
        "正在填充分析缓冲…", "扬声器播放", "时间轴", "谐波 ÷", "游标", "波形缩放", "平滑", \
        "循环区域", "入", "出", 0
    },
    {
        "مسجّل الصوت", "اللغة", "المصدر", "الميكروفون", "صوت النظام",
        "الجهاز", "تحديث", "مراقبة", "تسجيل", "إيقاف",
        "جاهز", "مراقبة", "يسجّل", "الإدخال", "الطيف",
        "الذروة", "الإطارات", "المفقود", "الاستدعاء", "تم الحفظ",
        "لا يوجد جهاز", "شبه شفاف",
        VR_COPY_COMMON_TAIL, 1
    },
};

static const char *k_names[] = {
    "English", "Deutsch", "Français", "Español", "Italiano", "中文", "العربية"
};

int vr_lang_count(void) {
    return (int)(sizeof k_copy / sizeof k_copy[0]);
}

const char *vr_lang_name(int index) {
    if (index < 0 || index >= vr_lang_count()) index = 0;
    return k_names[index];
}

const vr_copy *vr_copy_get(int index) {
    if (index < 0 || index >= vr_lang_count()) index = 0;
    return &k_copy[index];
}