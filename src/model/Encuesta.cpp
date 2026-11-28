#include "../../include/model/Encuesta.h"

Encuesta::Encuesta() {
    id = "";
    telefonoUsuario = "";
    departamento = "";
    calificacion = 5;
    comentario = "";
}

Encuesta::Encuesta(std::string id, std::string telefonoUsuario,
                   std::string departamento, int calificacion,
                   std::string comentario)
    : id(id), telefonoUsuario(telefonoUsuario), departamento(departamento),
      calificacion(calificacion), comentario(comentario) {}

std::string Encuesta::getId() const { return id; }
std::string Encuesta::getTelefonoUsuario() const { return telefonoUsuario; }
std::string Encuesta::getDepartamento() const { return departamento; }
int Encuesta::getCalificacion() const { return calificacion; }
std::string Encuesta::getComentario() const { return comentario; }

void Encuesta::setId(std::string nuevoId) { id = nuevoId; }
void Encuesta::setCalificacion(int nuevaCalificacion) { calificacion = nuevaCalificacion; }
void Encuesta::setComentario(std::string nuevoComentario) { comentario = nuevoComentario; }