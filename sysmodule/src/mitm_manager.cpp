/*
 * Copyright (c) 2021 p-sam
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "mitm_manager.hpp"
#include "file_utils.hpp"

ams::Result MitmManager::OnNeedsToAccept(int port_index, Server* server) {
	std::shared_ptr<Service> fsrv;
	ams::sm::MitmProcessInfo client_info;
	server->AcknowledgeMitmSession(std::addressof(fsrv), std::addressof(client_info));

#define _MITM_ACCEPT(INTERFACE, SERVICE) \
	this->AcceptMitmImpl(server, ams::sf::CreateSharedObjectEmplaced<INTERFACE, SERVICE>(decltype(fsrv)(fsrv), client_info), fsrv)

	switch (port_index) {
#ifdef HAVE_NSAM_CONTROL
		case MitmManagerPort_NsAm2:
			return _MITM_ACCEPT(NsServiceGetterMitmInterface, NsAm2MitmService);
#endif
#ifdef HAVE_NSRO_CONTROL
		case MitmManagerPort_NsRo:
			return _MITM_ACCEPT(NsServiceGetterMitmInterface, NsRoMitmService);
#endif
		AMS_UNREACHABLE_DEFAULT_CASE();
	}

#undef _MITM_ACCEPT
}

// Lienzo: anota qué programas corren (para hallar quién tiene ya el servicio).
static void LogRunningPrograms() {
	if (R_FAILED(pminfoInitialize())) {
		FileUtils::LogLine("pminfo no disponible");
		return;
	}
	for (u64 pid = 0; pid < 0x400; pid++) {
		u64 tid = 0;
		if (R_SUCCEEDED(pminfoGetProgramId(&tid, pid))) FileUtils::LogLine("  pid %3lu  programa %016lx", pid, tid);
	}
	pminfoExit();
}

ams::Result MitmManager::RegisterServers() {
	/* Lienzo: cada servicio por separado y sin abortar. Si otro módulo ya intercepta ns:am2/ns:ro,
	   sm responde AlreadyRegistered (0x815): se anota en el registro y se sigue con el otro. */
	int ok = 0;
#define _MITM_REGISTER_SERVER(SERVICE, PORT) \
	do { \
		ams::Result rc = this->RegisterMitmServer<SERVICE>(PORT, SERVICE::GetServiceName()); \
		FileUtils::LogLine("Registrar %s: 0x%x%s", #SERVICE, rc.GetValue(), R_SUCCEEDED(rc) ? " (ok)" : " (FALLO, se omite)"); \
		if (R_SUCCEEDED(rc)) ok++; \
	} while (0)

#ifdef HAVE_NSAM_CONTROL
	{
		/* ns:am2 es el que usa el HOME. Si ya está tomado, se anotan los programas y se reintenta 1 min. */
		bool listed = false;
		for (int i = 0; i < 13; i++) {
			ams::Result rc = this->RegisterMitmServer<NsAm2MitmService>(MitmManagerPort_NsAm2, NsAm2MitmService::GetServiceName());
			FileUtils::LogLine("Registrar NsAm2MitmService (intento %d): 0x%x%s", i + 1, rc.GetValue(), R_SUCCEEDED(rc) ? " (ok)" : " (FALLO)");
			if (R_SUCCEEDED(rc)) { ok++; break; }
			if (!listed) { LogRunningPrograms(); listed = true; }
			ams::os::SleepThread(ams::TimeSpan::FromSeconds(5));
		}
	}
#endif
#ifdef HAVE_NSRO_CONTROL
	_MITM_REGISTER_SERVER(NsRoMitmService, MitmManagerPort_NsRo);
#endif

#undef _MITM_REGISTER_SERVER

	this->m_registered = ok;
	return ams::ResultSuccess();
}
